/*
 * Testes das funções deste port. Não usam nenhum arquivo do jogo.
 *
 * Cada função é chamada como o jogo chamaria: pelo NID, com os argumentos nos registradores r3 em diante e os dados na
 * memória do PS3. A fila de descompactação é testada também com várias threads ao mesmo tempo, com um consumidor que
 * segue as mesmas regras da biblioteca da SPU.
 */
#include "ppu_recomp.h"
#include "spu_context.h"

#include "arquivos.h"
#include "funcoes.h"
#include "imports_do_jogo.h"
#include "memoria.h"
#include "opcoes.h"
#include "ps3emu/nid.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

/* ---------------------------------------------------------------------------
 * O que vem do ps3recomp
 * -----------------------------------------------------------------------*/
struct MsgDialogHostEvent;
extern "C" {
void ps3_load_prx_modules(void);   /* funcoes.cpp */
void ppu_hle_init(void);
void ppu_sysprx_register(void);
void ppu_fs_register(void);
void lv2_init_syscalls(void);
void lv2_syscall(ppu_context* ctx);   /* o número da chamada vai em r11 */
void ps3_hle_call(uint32_t nid, ppu_context* ctx);
int  ps3_hle_has(uint32_t nid);
void ppu_resv_register(ppu_context* c);
extern PPU_THREAD_LOCAL ppu_context* g_active_ctx;

typedef void (*ps3_guest_caller_fn)(uint32_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t,
                                    uint64_t);
extern ps3_guest_caller_fn g_ps3_guest_caller;
int32_t ps3_sysutil_language(void);
void    cellKb_keyEvent(uint32_t port, uint16_t keycode, int pressed);

/* Os comandos da SPU que leem uma linha de 128 bytes e a gravam só se ninguém mexeu nela no meio. */
void spu_wrch(spu_context* ctx, uint32_t channel, u128 value);
void spu_taskset_signal_task(uint32_t taskset_ea, uint32_t taskId);
void spurs_taskset_init(uint32_t taskset_ea, uint32_t spurs_ea, uint64_t args, uint32_t wid, uint32_t size,
                        uint32_t evf1, uint32_t evf2);
void spurs_taskset_add_task(uint32_t taskset_ea, uint32_t taskId, uint64_t elf_ea, uint64_t context,
                            const uint32_t arg[4], const uint32_t ls_pattern[4]);
void spurs_taskset_bitset_update(uint32_t bitset_ea, uint32_t taskId, int set);
int  spu_run_with_halt(void (*programa)(spu_context*), spu_context* ctx);   /* volta quando a tarefa termina */
void parar_spu(spu_context* ctx);   /* eventos_spu.cpp */
}
#include "../libs/system/msgdialog_host.h"

namespace {

int conferencias = 0, falhas = 0;

#define CONFERIR(condicao)                                                       \
    do {                                                                         \
        conferencias++;                                                          \
        if (!(condicao)) {                                                       \
            falhas++;                                                            \
            printf("  FALHOU, linha %d: %s\n", __LINE__, #condicao);             \
        }                                                                        \
    } while (0)

#define IGUAL(obtido, esperado)                                                                        \
    do {                                                                                               \
        const uint64_t o_ = (uint64_t)(obtido), e_ = (uint64_t)(esperado);                             \
        conferencias++;                                                                                \
        if (o_ != e_) {                                                                                \
            falhas++;                                                                                  \
            printf("  FALHOU, linha %d: %s = 0x%llX, esperado 0x%llX\n", __LINE__, #obtido,            \
                   (unsigned long long)o_, (unsigned long long)e_);                                    \
        }                                                                                              \
    } while (0)

void secao(const char* nome)
{
    printf("== %s\n", nome);
    fflush(stdout);
}

/* Um port de mentira, com a pasta jogo e o disco do PS3 dentro dela. */
const std::filesystem::path PASTA_DE_TESTE = std::filesystem::temp_directory_path() / "teste-super-stardust";
const std::filesystem::path JOGO = PASTA_DE_TESTE / "port" / "jogo";

/* Um pedaço da memória do PS3 só dos testes. */
constexpr uint32_t DADOS = 0x20000000;
constexpr uint32_t PILHA = 0x0FE00000;

/* Uma thread do PS3: registradores próprios e um pedaço da pilha. */
struct Thread {
    ppu_context ctx;
    explicit Thread(uint32_t numero)
    {
        memset(&ctx, 0, sizeof ctx);
        ctx.thread_id = numero;
        ctx.gpr[1] = PILHA + 0x10000u * numero;
        ppu_resv_register(&ctx);
        g_active_ctx = &ctx;
    }
    ~Thread() { g_active_ctx = nullptr; }
    uint32_t chamar(const char* nome, std::initializer_list<uint64_t> args)
    {
        for (int r = 3; r <= 10; r++) ctx.gpr[r] = 0xDEADBEEFull;   /* lixo nos registradores que a função não usa */
        int r = 3;
        for (uint64_t a : args) ctx.gpr[r++] = a;
        ps3_hle_call(ps3_compute_nid(nome), &ctx);
        return (uint32_t)ctx.gpr[3];
    }
};

/* ps3_hle_call só vê o contexto: o registro das threads dura até o fim do programa, então elas também. */
Thread& principal()
{
    static Thread t(1);
    return t;
}
uint32_t chamar(const char* nome, std::initializer_list<uint64_t> args) { return principal().chamar(nome, args); }

/* ---------------------------------------------------------------------------
 * Quem responde
 * -----------------------------------------------------------------------*/
const ImportDoJogo DO_PORT[] = {
    {0x8A85674D, "_cellSpursLFQueuePushBody"},
    {0x011EE38B, "_cellSpursLFQueueInitialize"},
    {0x73E06F91, "cellSpursLFQueueDetachLv2EventQueue"},
    {0x3A33C1FD, "_cellGcmFunc15"},
    {0x42B23552, "sys_prx_register_library"},
    {0xFAA275A4, "cellVideoOutGetScreenSize"},
    {0xFF0A21B7, "cellKbRead"},
    {0x3E22CB4B, "cellMsgDialogOpenErrorCode"},
    {0x01220224, "cellRescGcmSurface2RescSrc"},
    {0x0D3C22CE, "cellRescSetWaitFlip"},
    {0xAD218FAF, "sceNpDrmIsAvailable"},
    {0xA1709ABD, "sceNpManagerGetEntitlementById"},
    {0xEEF51BE0, "sceNpCommerce2ExecuteStoreBrowse"},
    {0xC94F6939, "accept"},
    {0x64F66D35, "connect"},
    {0xDC751B40, "send"},
    {0x28E208BB, "listen"},
    {0xDABBC2C0, "inet_addr"},
    {0xA789E631, "cellSpursShutdownTaskset"},
    {0x9F72ADD3, "cellSpursJoinTaskset"},
    {0xA322DB75, "cellVideoOutGetResolutionAvailability"},
    {0x40E895D3, "cellSysutilGetSystemParamInt"},
    {0xA11552F6, "cellSysutilGetBgmPlaybackStatus"},
};

/* Roda com só as funções do port registradas. */
void testar_registro()
{
    secao("as 23 funções do port estão registradas");
    for (const ImportDoJogo& f : DO_PORT) {
        IGUAL(ps3_compute_nid(f.nome), f.nid);
        CONFERIR(ps3_hle_has(f.nid));
        if (!ps3_hle_has(f.nid)) printf("    %s\n", f.nome);
    }
}

void testar_imports()
{
    secao("as 199 funções que o jogo pede têm resposta");
    int quantas = 0;
    for (const ImportDoJogo& f : IMPORTS_DO_JOGO) {
        quantas++;
        CONFERIR(ps3_hle_has(f.nid));
        if (!ps3_hle_has(f.nid)) printf("    sem resposta: %s (0x%08X)\n", f.nome, f.nid);
    }
    IGUAL(quantas, 199);
}

/* ---------------------------------------------------------------------------
 * Vídeo
 * -----------------------------------------------------------------------*/
void testar_video()
{
    secao("tamanho da tela");
    vm_write32(DADOS, 0x12345678);
    IGUAL(chamar("cellVideoOutGetScreenSize", {0, DADOS}), 0x8002B228);
    IGUAL(principal().ctx.gpr[3], 0xFFFFFFFF8002B228ull);   /* erro negativo também em 64 bits */
    IGUAL(chamar("cellVideoOutGetScreenSize", {1, DADOS}), 0x8002B225);
    IGUAL(chamar("cellVideoOutGetScreenSize", {0, 0}), 0x8002B222);
    IGUAL(vm_read32(DADOS), 0x12345678);

    secao("a TV é de 1080p ou só vai até 720p");
    enum { M1080 = 1, M720 = 2, M480 = 4, M720_3D = 0x81 };
    for (const bool de_1080p : {true, false}) {
        stardust::tv_de_1080p = de_1080p;
        IGUAL(chamar("cellVideoOutGetResolutionAvailability", {0, M1080, 0, 0}), de_1080p);
        IGUAL(chamar("cellVideoOutGetResolutionAvailability", {0, M720, 0, 0}), 1);
        IGUAL(chamar("cellVideoOutGetResolutionAvailability", {0, M480, 0, 0}), 1);
        IGUAL(chamar("cellVideoOutGetResolutionAvailability", {0, M720_3D, 0, 0}), 0);
        IGUAL(chamar("cellVideoOutGetResolutionAvailability", {1, M720, 0, 0}), 0);   /* a segunda saída não existe */
    }

    secao("_cellGcmFunc15");
    IGUAL(chamar("_cellGcmFunc15", {DADOS}), 0);

    secao("superfície para o redimensionamento (480p e 576p)");
    const uint32_t sup = DADOS + 0x100, src = DADOS + 0x200;
    struct { uint8_t tipo, serrilhado, formato; uint32_t formato_esperado; uint16_t largura, altura; } casos[] = {
        {1, 0, 8, 0x85 | 0x20, 1280, 720},    /* A8R8G8B8 linear, o caso comum */
        {1, 0, 5, 0x85 | 0x20, 1280, 720},
        {2, 0, 8, 0x85, 1280, 720},
        {1, 3, 8, 0x85 | 0x20, 2560, 720},    /* duas amostras por pixel */
        {1, 4, 8, 0x85 | 0x20, 2560, 1440},   /* quatro */
        {1, 5, 8, 0x85 | 0x20, 2560, 1440},
        {1, 0, 1, 0x82 | 0x20, 1280, 720},
        {1, 0, 3, 0x84 | 0x20, 1280, 720},
        {1, 0, 9, 0x81 | 0x20, 1280, 720},
        {1, 0, 10, 0x8B | 0x20, 1280, 720},
        {1, 0, 11, 0x9A | 0x20, 1280, 720},
        {1, 0, 12, 0x9B | 0x20, 1280, 720},
        {1, 0, 13, 0x9C | 0x20, 1280, 720},
    };
    for (const auto& c : casos) {
        for (uint32_t o = 0; o < 0x40; o += 4) vm_write32(sup + o, 0xA5A5A5A5);
        for (uint32_t o = 0; o < 0x20; o += 4) vm_write32(src + o, 0x5A5A5A5A);
        vm_write8(sup + 0x00, c.tipo);
        vm_write8(sup + 0x01, c.serrilhado);
        vm_write8(sup + 0x02, c.formato);
        vm_write32(sup + 0x08, 0x00C80000);   /* posição da cor */
        vm_write32(sup + 0x18, 5120);         /* bytes por linha */
        vm_write16(sup + 0x34, 1280);
        vm_write16(sup + 0x36, 720);
        IGUAL(chamar("cellRescGcmSurface2RescSrc", {sup, src}), 0);
        IGUAL(vm_read32(src + 0), c.formato_esperado);
        IGUAL(vm_read32(src + 4), 5120);
        IGUAL(vm_read16(src + 8), c.largura);
        IGUAL(vm_read16(src + 10), c.altura);
        IGUAL(vm_read32(src + 12), 0x00C80000);
        IGUAL(vm_read32(src + 16), 0x5A5A5A5A);   /* nada além dos 16 bytes */
    }
    IGUAL(chamar("cellRescGcmSurface2RescSrc", {0, src}), 0x80210304);
    IGUAL(chamar("cellRescGcmSurface2RescSrc", {sup, 0}), 0x80210304);
    vm_write8(sup + 0x02, 7);   /* não existe */
    IGUAL(chamar("cellRescGcmSurface2RescSrc", {sup, src}), 0x80210304);

    secao("cellRescSetWaitFlip");
    const auto antes = std::chrono::steady_clock::now();
    IGUAL(chamar("cellRescSetWaitFlip", {DADOS}), 0);
    CONFERIR(std::chrono::steady_clock::now() - antes < std::chrono::seconds(2));   /* nunca espera para sempre */
}

/* ---------------------------------------------------------------------------
 * PSN e a janela de erro
 * -----------------------------------------------------------------------*/
std::string janela_texto;
uint32_t janela_tipo = 0;
int janelas = 0;
void ao_abrir_janela(const MsgDialogHostEvent* e, void*)
{
    if (e->event != MSGDIALOG_HOST_OPEN) return;
    janelas++;
    janela_texto = e->text ? e->text : "";
    janela_tipo = e->type;
}

int retornos = 0;
uint64_t retorno_opd = 0, retorno_botao = 0, retorno_dados = 0;
void retorno_do_jogo(uint32_t opd, uint64_t a0, uint64_t a1, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t)
{
    retornos++;
    retorno_opd = opd, retorno_botao = a0, retorno_dados = a1;
}

void testar_psn()
{
    secao("pacotes extras: nunca \"comprado\"");
    const uint32_t nome = DADOS + 0x300, dados = DADOS + 0x340;
    const char* pacote = "EP9000-NPEA00014_00-TESTE";
    for (size_t i = 0; i <= strlen(pacote); i++) vm_write8(nome + (uint32_t)i, (uint8_t)pacote[i]);
    vm_write32(dados, 0x12345678);
    IGUAL(chamar("sceNpManagerGetEntitlementById", {nome, dados}), 0x8002AA01);   /* antes de sceNpInit */
    IGUAL(chamar("sceNpInit", {0x20000, DADOS + 0x10000}), 0);
    IGUAL(chamar("sceNpManagerGetEntitlementById", {nome, dados}), 0x8002AA06);
    IGUAL(chamar("sceNpManagerGetEntitlementById", {0, dados}), 0x8002AA03);
    IGUAL(vm_read32(dados), 0x12345678);

    secao("licença: só com o .edat já aberto pelo RPCS3");
    namespace fs = std::filesystem;
    const fs::path disco = JOGO / "dev_hdd0", usrdir = disco / "game" / "TESTE";
    std::error_code ec;
    fs::remove_all(PASTA_DE_TESTE, ec);
    fs::create_directories(usrdir, ec);
    stardust::definir("PS3_HDD0_ROOT", disco.generic_string().c_str());
    const auto gravar = [&](const char* arquivo, const std::string& conteudo) {
        FILE* f = fopen((usrdir / arquivo).generic_string().c_str(), "wb");
        if (!f) return;
        fwrite(conteudo.data(), 1, conteudo.size(), f);
        fclose(f);
    };
    const auto licenca = [&](const char* caminho) {
        const uint32_t arquivo = DADOS + 0x380;
        for (size_t i = 0; i <= strlen(caminho); i++) vm_write8(arquivo + (uint32_t)i, (uint8_t)caminho[i]);
        return chamar("sceNpDrmIsAvailable", {dados, arquivo});
    };
    constexpr uint32_t SEM_LICENCA = 0x80029521;
    /* Um .edat inventado: o começo certo, 10 bytes de conteúdo e o resto em branco. */
    std::string edat(320, '\0');
    edat.replace(0, 3, "NPD");
    edat[0x8F] = 10;
    IGUAL(licenca("/dev_hdd0/game/TESTE/reg.edat"), SEM_LICENCA);    /* nem o .edat existe */
    gravar("reg.edat", edat);
    IGUAL(licenca("/dev_hdd0/game/TESTE/reg.edat"), SEM_LICENCA);    /* fechado */
    gravar("reg.edat.unedat", "");
    IGUAL(licenca("/dev_hdd0/game/TESTE/reg.edat"), SEM_LICENCA);    /* o RPCS3 parou no meio */
    gravar("reg.edat.unedat", "123456789");
    IGUAL(licenca("/dev_hdd0/game/TESTE/reg.edat"), SEM_LICENCA);
    gravar("reg.edat.unedat", "1234567890");
    IGUAL(licenca("/dev_hdd0/game/TESTE/reg.edat"), 0);
    gravar("outro.edat", edat);
    IGUAL(licenca("/dev_hdd0/game/TESTE/outro.edat"), SEM_LICENCA);  /* a licença de um não vale para o outro */
    gravar("reg.edat", std::string(320, '\0'));
    IGUAL(licenca("/dev_hdd0/game/TESTE/reg.edat"), SEM_LICENCA);    /* não é um .edat */
    gravar("reg.edat", edat.substr(0, 0x8F));
    IGUAL(licenca("/dev_hdd0/game/TESTE/reg.edat"), SEM_LICENCA);    /* cortado */
    IGUAL(chamar("sceNpDrmIsAvailable", {dados, 0}), 0x80029502);
    fs::remove_all(PASTA_DE_TESTE, ec);

    secao("PS Store");
    IGUAL(chamar("sceNpCommerce2ExecuteStoreBrowse", {0, nome, 0}), 0x8002AA0C);

    secao("janela de erro");
    const int32_t idioma = ps3_sysutil_language();
    const bool portugues = idioma == 7 || idioma == 17;
    printf("  idioma do sistema: %d\n", (int)idioma);
    msgdialog_host_set_listener(ao_abrir_janela, nullptr);
    g_ps3_guest_caller = retorno_do_jogo;
    const uint32_t pilha = (uint32_t)principal().ctx.gpr[1];
    for (uint32_t o = 0; o < 0x100; o += 4) vm_write32(pilha + o, 0xC0C0C0C0);   /* o que o jogo guarda na pilha */
    IGUAL(chamar("cellMsgDialogOpenErrorCode", {0x80029564, 0x00700000, 0x00800000, 0}), 0);
    IGUAL(janelas, 1);
    IGUAL(janela_tipo, 0x20);   /* erro, com botão OK */
    const std::string esperado = portugues ? "Ocorreu um erro. (80029564)" : "An error has occurred. (80029564)";
    CONFERIR(janela_texto == esperado);
    if (janela_texto != esperado) printf("    texto: %s\n", janela_texto.c_str());
    bool pilha_intacta = true;
    for (uint32_t o = 0; o < 0x100; o += 4)
        if (o != 0x28 && o != 0x2C && vm_read32(pilha + o) != 0xC0C0C0C0) pilha_intacta = false;
    CONFERIR(pilha_intacta);   /* 0x28 é onde toda chamada de sistema guarda o r2 */
    IGUAL(retornos, 0);        /* a resposta só chega quando o jogo consulta o sistema */
    chamar("cellSysutilCheckCallback", {});
    IGUAL(retornos, 1);
    IGUAL(retorno_opd, 0x00700000);
    IGUAL(retorno_botao, 1);
    IGUAL(retorno_dados, 0x00800000);
    msgdialog_host_set_listener(nullptr, nullptr);
    g_ps3_guest_caller = nullptr;
}

/* ---------------------------------------------------------------------------
 * Sistema
 * -----------------------------------------------------------------------*/
void testar_sistema()
{
    secao("sys_prx_register_library");
    IGUAL(chamar("sys_prx_register_library", {DADOS}), 0);

    secao("idioma: o jogo só conhece o português de Portugal");
    const uint32_t valor = DADOS + 0x3C0;
    IGUAL(chamar("cellSysutilGetSystemParamInt", {0x0111, valor}), 0);
    IGUAL(vm_read32(valor), ps3_sysutil_language() == 17 ? 7 : ps3_sysutil_language());
    IGUAL(chamar("cellSysutilGetSystemParamInt", {0x0112, valor}), 0);
    IGUAL(vm_read32(valor), 1);                                /* o botão de confirmar é o X */
    CONFERIR((int32_t)chamar("cellSysutilGetSystemParamInt", {0x0111, 0}) < 0);

    secao("a música do jogador: sempre parada, para o jogo tocar a dele");
    const uint32_t musica = DADOS + 0x3D0;
    vm_write32(musica - 4, 0xDEADBEEF);
    for (uint32_t i = 0; i <= 32; i += 4) vm_write32(musica + i, 0xDEADBEEF);
    IGUAL(chamar("cellSysutilGetBgmPlaybackStatus", {musica}), 0);
    IGUAL(vm_read32(musica), 0x01000000);                      /* 1 é "parada"; 0 seria "tocando" */
    for (uint32_t i = 4; i < 32; i += 4) IGUAL(vm_read32(musica + i), 0);
    IGUAL(vm_read32(musica - 4), 0xDEADBEEF);                  /* a resposta tem 32 bytes: nada em volta pode mudar */
    IGUAL(vm_read32(musica + 32), 0xDEADBEEF);
    IGUAL(chamar("cellSysutilGetBgmPlaybackStatus", {0}), 0x8002B101);

    secao("teclado");
    const uint32_t dados = DADOS + 0x400;
    CONFERIR((int32_t)chamar("cellKbRead", {0, dados}) < 0);   /* antes de cellKbInit */
    IGUAL(chamar("cellKbInit", {1}), 0);
    IGUAL(chamar("cellKbRead", {0, dados}), 0);
    IGUAL(vm_read32(dados + 8), 0);        /* nenhuma tecla */
    cellKb_keyEvent(0, 0x04, 1);           /* aperta A */
    IGUAL(chamar("cellKbRead", {0, dados}), 0);
    IGUAL(vm_read32(dados + 8), 1);
    IGUAL(vm_read16(dados + 12), 'a');
    cellKb_keyEvent(0, 0x04, 0);           /* solta */
    IGUAL(chamar("cellKbRead", {0, dados}), 0);
    IGUAL(vm_read32(dados + 8), 0);
    CONFERIR((int32_t)chamar("cellKbRead", {5, dados}) < 0);   /* teclado que não existe */
    IGUAL(chamar("cellKbEnd", {}), 0);
}

/* ---------------------------------------------------------------------------
 * As opções do launcher
 * -----------------------------------------------------------------------*/
void testar_opcoes()
{
    secao("stardust.ini");
    const std::filesystem::path arquivo = std::filesystem::temp_directory_path() / "teste-super-stardust.ini";
    const auto com = [&](const char* texto) {
        FILE* f = fopen(arquivo.generic_string().c_str(), "wb");
        if (f) fputs(texto, f), fclose(f);
        return stardust::ler_opcoes(arquivo);
    };
    std::error_code ec;
    std::filesystem::remove(arquivo, ec);
    stardust::Opcoes o = stardust::ler_opcoes(arquivo);   /* sem o arquivo */
    CONFERIR(o.altura == 1080 && !o.tela_cheia && !o.sem_borda && !o.fsr1 && o.carregar_shaders);

    /* Cada resolução: a altura, o que o jogo desenha e o tamanho final, arredondado como o ps3recomp faz. */
    constexpr struct { const char* nome; int altura, no_ps3, largura; } CASOS[] = {
        {"480p", 480, 720, 853},   {"720p", 720, 720, 1280},    {"900p", 900, 1080, 1600}, {"1080p", 1080, 1080, 1920},
        {"1440p", 1440, 1080, 2560}, {"1800p", 1800, 1080, 3200}, {"4K", 2160, 1080, 3840}};
    for (const auto& c : CASOS) {
        o = com((std::string("resolucao=") + c.nome + "\r\n").c_str());
        IGUAL(o.altura, c.altura);
        IGUAL(stardust::altura_no_ps3(o), c.no_ps3);
        IGUAL((int)(c.no_ps3 * stardust::escala(o) + 0.5), c.altura);
        IGUAL((int)(c.no_ps3 * 16 / 9 * stardust::escala(o) + 0.5), c.largura);
    }
    o = com("# comentário\r\nresolucao = 4K \r\ntela=sem_borda\r\nfsr1=1\r\ncarregar_shaders=0\r\n");
    CONFERIR(o.altura == 2160 && o.sem_borda && !o.tela_cheia && o.fsr1 && !o.carregar_shaders);
    o = com("tela=tela_cheia\nresolucao=8K\nqualquer coisa\n=\n#fsr1=1\n");   /* o que não faz sentido é ignorado */
    CONFERIR(o.altura == 1080 && o.tela_cheia && !o.sem_borda && !o.fsr1 && o.carregar_shaders);
    std::filesystem::remove(arquivo, ec);
}

/* ---------------------------------------------------------------------------
 * O dump em qualquer pasta
 * -----------------------------------------------------------------------*/
void testar_dump()
{
    secao("o dump em qualquer pasta");
    namespace fs = std::filesystem;
    const fs::path dentro = stardust::jogo_no_port(JOGO), fora = PASTA_DE_TESTE / fs::path(u8"Jogos do João") / "NPEA00014";
    std::error_code ec;
    fs::remove_all(PASTA_DE_TESTE, ec);
    fs::create_directories(dentro / "USRDIR", ec);
    fs::create_directories(fora / "USRDIR", ec);
    const auto gravar = [](const fs::path& arquivo, const std::string& texto) {
        std::ofstream(arquivo, std::ios::binary) << texto;
    };
    const auto ler = [](const fs::path& arquivo) {
        std::ifstream f(arquivo, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(f), {});
    };
    const auto anotar = [&](const fs::path& pasta, const char* fim) {
        const std::u8string endereco = pasta.u8string();
        gravar(JOGO.parent_path() / "pasta_do_jogo.txt", std::string(endereco.begin(), endereco.end()) + fim);
    };
    /* O jogo abre, lê ou grava um arquivo da pasta dele. */
    constexpr uint32_t CAMINHO = DADOS + 0x400, NUMERO = DADOS + 0x500, QUANTOS = DADOS + 0x508, TEXTO = DADOS + 0x510;
    const auto abrir = [&](const char* nome, uint32_t modo) {
        const std::string inteiro = std::string("/dev_hdd0/game/NPEA00014/USRDIR/") + nome;
        for (size_t i = 0; i <= inteiro.size(); i++) vm_write8(CAMINHO + (uint32_t)i, (uint8_t)inteiro.c_str()[i]);
        return chamar("cellFsOpen", {CAMINHO, modo, NUMERO, 0, 0}) == 0;
    };
    const auto no_jogo = [&](const char* nome) {
        std::string texto;
        if (!abrir(nome, 0)) return std::string("não abre");
        chamar("cellFsRead", {vm_read32(NUMERO), TEXTO, 64, QUANTOS});
        for (uint32_t i = 0; i < vm_read32(QUANTOS + 4); i++) texto += (char)vm_read8(TEXTO + i);
        chamar("cellFsClose", {vm_read32(NUMERO)});
        return texto;
    };
    const auto jogo_grava = [&](const char* nome, const char* texto) {
        constexpr uint32_t GRAVAR_DO_ZERO = 0x241;
        if (!abrir(nome, GRAVAR_DO_ZERO)) return false;
        for (size_t i = 0; i < strlen(texto); i++) vm_write8(TEXTO + (uint32_t)i, (uint8_t)texto[i]);
        chamar("cellFsWrite", {vm_read32(NUMERO), TEXTO, strlen(texto), QUANTOS});
        return chamar("cellFsClose", {vm_read32(NUMERO)}) == 0;
    };

    gravar(dentro / "USRDIR" / "musica.mp3", "de dentro");
    gravar(dentro / "USRDIR" / "EBOOT.ELF", "aberto");
    gravar(fora / "USRDIR" / "musica.mp3", "de fora");
    gravar(fora / "USRDIR" / "GAMEOPT.DAT", "do PS3");
    gravar(fora / "USRDIR" / "reg.edat", "trancada");

    CONFERIR(stardust::usar_dump(JOGO) == dentro);      /* sem o pasta_do_jogo.txt */
    CONFERIR(no_jogo("musica.mp3") == "de dentro");
    anotar(fora, "\r\n");
    CONFERIR(stardust::usar_dump(JOGO) == dentro);      /* essa pasta ainda não tem o jogo */
    CONFERIR(no_jogo("musica.mp3") == "de dentro");
    anotar(PASTA_DE_TESTE / "não existe", "\n");
    CONFERIR(stardust::usar_dump(JOGO) == dentro);
    anotar(dentro, "\n");
    CONFERIR(stardust::usar_dump(JOGO) == dentro);

    gravar(fora / "USRDIR" / "EBOOT.BIN", "trancado");
    anotar(fora, "\n");
    CONFERIR(stardust::usar_dump(JOGO) == dentro);      /* uma cópia incompleta */
    gravar(fora / "USRDIR" / "stream.dat", "modelos");
    const fs::path de_perto = fs::path("..") / fs::path(u8"Jogos do João") / "NPEA00014";
    anotar(de_perto, "\n");                             /* a partir da pasta do port */
    CONFERIR(fs::equivalent(stardust::usar_dump(JOGO), fora, ec));
    anotar(fora, "\r\n");
    CONFERIR(stardust::usar_dump(JOGO) == fora);
    CONFERIR(no_jogo("musica.mp3") == "de fora");
    CONFERIR(no_jogo("nada.mp3") == "não abre");
    gravar(dentro / "USRDIR" / "so_dentro.txt", "só aqui");
    CONFERIR(no_jogo("so_dentro.txt") == "só aqui");

    /* A licença: a que o RPCS3 abriu dentro do port. Antes disso, a do dump. */
    CONFERIR(no_jogo("reg.edat") == "trancada");
    gravar(dentro / "USRDIR" / "reg.edat", "aberta");
    CONFERIR(no_jogo("reg.edat") == "aberta");

    /* As opções vêm do dump na primeira vez. Depois valem as do port, e a pasta do dump nunca muda. */
    CONFERIR(no_jogo("GAMEOPT.DAT") == "do PS3");
    CONFERIR(jogo_grava("GAMEOPT.DAT", "do PC"));
    CONFERIR(no_jogo("GAMEOPT.DAT") == "do PC");
    stardust::usar_dump(JOGO);
    CONFERIR(no_jogo("GAMEOPT.DAT") == "do PC");
    CONFERIR(ler(fora / "USRDIR" / "GAMEOPT.DAT") == "do PS3");
    CONFERIR(ler(dentro / "USRDIR" / "GAMEOPT.DAT") == "do PC");
    CONFERIR(jogo_grava("novo.dat", "criado"));
    CONFERIR(ler(dentro / "USRDIR" / "novo.dat") == "criado" && !fs::exists(fora / "USRDIR" / "novo.dat", ec));

    fs::remove(JOGO.parent_path() / "pasta_do_jogo.txt", ec);
    CONFERIR(stardust::usar_dump(JOGO) == dentro);
    fs::remove_all(PASTA_DE_TESTE, ec);
}

/* ---------------------------------------------------------------------------
 * Eventos para a SPU
 * -----------------------------------------------------------------------*/
uint32_t chamar_sistema(uint32_t numero, std::initializer_list<uint64_t> args)
{
    ppu_context& ctx = principal().ctx;
    int r = 3;
    for (uint64_t a : args) ctx.gpr[r++] = a;
    ctx.gpr[11] = numero;
    lv2_syscall(&ctx);
    return (uint32_t)ctx.gpr[3];
}

void testar_eventos_spu()
{
    secao("eventos para a SPU, como o FMOD usa");
    enum : uint32_t { CRIAR_FILA = 128, CRIAR_PORTA = 134, LIGAR_PORTA = 136, ENVIAR = 138, LIGAR_SPU = 193, SOLTAR_SPU = 194 };
    constexpr uint32_t SPU = 0x55, NUMERO = 58, RECEBER = 0x110;
    const uint32_t saida = DADOS + 0x640, atributos = DADOS + 0x660;
    for (uint32_t o = 0; o < 16; o += 4) vm_write32(atributos + o, 0);
    vm_write32(atributos, 2);       /* ordem de prioridade */
    vm_write32(atributos + 4, 2);   /* fila para a SPU */
    IGUAL(chamar_sistema(CRIAR_FILA, {saida, atributos, 0, 32}), 0);
    const uint32_t fila = vm_read32(saida);
    IGUAL(chamar_sistema(CRIAR_PORTA, {saida, 1, 0}), 0);
    const uint32_t porta = vm_read32(saida);
    IGUAL(chamar_sistema(LIGAR_PORTA, {porta, fila}), 0);
    IGUAL(chamar_sistema(LIGAR_SPU, {SPU, fila, NUMERO}), 0);

    spu_context* spu = new spu_context;
    spu_context_init(spu, SPU);
    const auto receber = [&](uint32_t numero) {
        spu_channel_write(&spu->ch_out_mbox, numero);
        spu->stop_code = RECEBER;
        spu->status = 0;
        parar_spu(spu);
    };
    /* Já há um evento na fila. */
    IGUAL(chamar_sistema(ENVIAR, {porta, 0x11, 0x22, 0x33}), 0);
    receber(NUMERO);
    IGUAL(spu->rcv_evt_n, 4);
    IGUAL(spu->rcv_evt[0], 0);
    IGUAL(spu->rcv_evt[1], 0x11);
    IGUAL(spu->rcv_evt[2], 0x22);
    IGUAL(spu->rcv_evt[3], 0x33);
    CONFERIR(spu->status == SPU_STATUS_RUNNING);
    /* Ainda não há: a SPU espera por ele. */
    std::atomic<bool> recebeu{false};
    std::thread som([&] {
        receber(NUMERO);
        recebeu = true;
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    CONFERIR(!recebeu);
    IGUAL(chamar_sistema(ENVIAR, {porta, 0x44, 0x55, 0x66}), 0);
    som.join();
    IGUAL(spu->rcv_evt[1], 0x44);
    /* Um número que ninguém ligou, e o mesmo depois de desligar. */
    receber(NUMERO + 1);
    IGUAL(spu->rcv_evt_n, 1);
    CONFERIR(spu->rcv_evt[0] != 0);
    IGUAL(chamar_sistema(SOLTAR_SPU, {SPU, NUMERO}), 0);
    CONFERIR(chamar_sistema(SOLTAR_SPU, {SPU, NUMERO}) != 0);
    receber(NUMERO);
    IGUAL(spu->rcv_evt_n, 1);
    delete spu;
}

/* ---------------------------------------------------------------------------
 * Rede
 * -----------------------------------------------------------------------*/
void testar_rede()
{
    secao("rede, sem internet");
    IGUAL(chamar("accept", {3, 0, 0}), 0xFFFFFFFF);
    IGUAL(principal().ctx.gpr[3], 0xFFFFFFFFFFFFFFFFull);   /* o jogo testa "menor que zero" */
    const uint32_t erro = chamar("_sys_net_errno_loc", {});
    IGUAL(vm_read32(erro), 35);                             /* "agora não": o código que o jogo compara */
    IGUAL(chamar("connect", {3, DADOS, 16}), 0xFFFFFFFF);
    IGUAL(chamar("send", {3, DADOS, 100, 0}), 0xFFFFFFFF);
    IGUAL(chamar("listen", {3, 1}), 0);
    const uint32_t texto = DADOS + 0x600;
    const char* endereco = "192.168.0.1";
    for (size_t i = 0; i <= strlen(endereco); i++) vm_write8(texto + (uint32_t)i, (uint8_t)endereco[i]);
    IGUAL(chamar("inet_addr", {texto}), 0xC0A80001);
    vm_write8(texto, 'x');
    IGUAL(chamar("inet_addr", {texto}), 0xFFFFFFFF);
}

/* ---------------------------------------------------------------------------
 * A fila de descompactação
 * -----------------------------------------------------------------------*/
constexpr uint32_t SPURS = 0x21000000, CONJUNTO = 0x21010000, OUTRO_CONJUNTO = 0x21020000, FILA = 0x21030000;
constexpr uint32_t BUFFER = FILA + 0x80;   /* o jogo põe o buffer logo depois da fila */
constexpr uint32_t TAMANHO = 32, VAGAS = 16;
constexpr uint32_t CHEIA = 0x80410901;
constexpr uint32_t SINALIZADAS = 0x40;     /* no conjunto de tarefas: um bit por tarefa que recebeu sinal */

uint32_t criar_fila() { return chamar("_cellSpursLFQueueInitialize", {SPURS | 1, FILA, BUFFER, TAMANHO, VAGAS, 3}); }

/* Dois conjuntos de tarefas no mesmo SPURS, como no jogo. Só as tarefas de CONJUNTO usam a fila. */
void criar_tarefas()
{
    spurs_taskset_init(OUTRO_CONJUNTO, SPURS, 0, 0, 0x1900, 0, 0);
    spurs_taskset_init(CONJUNTO, SPURS, 0, 0, 0x1900, 0, 0);
    const uint32_t outra_coisa[4] = {DADOS, 0, 0, 0}, fila[4] = {FILA, 0, 0, 0};
    for (uint32_t t = 0; t < 16; t++) {
        spurs_taskset_add_task(OUTRO_CONJUNTO, t, 0, 0, outra_coisa, nullptr);
        spurs_taskset_add_task(CONJUNTO, t, 0, 0, fila, nullptr);
    }
}

/* Os contadores de quem espera, módulo 30. */
uint32_t mais(uint32_t w, int desloca)
{
    const uint32_t c = (w >> desloca) & 0x1F;
    return (w & ~(0x1Fu << desloca)) | ((c == 29 ? 0 : c + 1) << desloca);
}
uint32_t contador(uint32_t w, int desloca) { return (w >> desloca) & 0x1F; }
uint32_t dif30(uint32_t a, uint32_t b) { return a >= b ? a - b : a + 30 - b; }
uint32_t dif(uint32_t de, uint32_t ate) { return ate >= de ? ate - de : ate + 2 * VAGAS - de; }
enum { ENTROU = 0, ATENDIDO = 5, ACORDADO = 10 };

/* O lado da SPU, com os comandos atômicos de verdade do ps3recomp: lê a linha inteira e grava só se ninguém mexeu nela
 * no meio (GETLLAR e PUTLLC). Se alguém mexeu, começa de novo. */
struct Spu {
    spu_context* ctx;
    explicit Spu(uint32_t numero)
    {
        ctx = new spu_context;   /* o ps3recomp guarda o endereço até o fim do programa */
        spu_context_init(ctx, numero);
    }
    void comando(uint32_t linha, uint32_t cmd)
    {
        ctx->mfc_lsa = 0;
        ctx->mfc_eal = linha;
        u128 v;
        memset(&v, 0, sizeof v);
        v._u32[0] = cmd;
        spu_wrch(ctx, MFC_Cmd, v);
    }
    void ler(uint32_t linha) { comando(linha, MFC_GETLLAR_CMD); }
    bool gravar(uint32_t linha)
    {
        comando(linha, MFC_PUTLLC_CMD);
        return !(ctx->atomic_stat & 1);
    }
    uint32_t meia(uint32_t o) const { return (uint32_t)(ctx->ls[o] << 8 | ctx->ls[o + 1]); }
    void meia(uint32_t o, uint32_t v) { ctx->ls[o] = (uint8_t)(v >> 8), ctx->ls[o + 1] = (uint8_t)v; }
};
enum : uint32_t { M_H1 = 0, M_H2 = 2, M_H3 = 4, M_H4 = 6, M_H5 = 8 };

Spu& spu(uint32_t n)
{
    static std::vector<Spu*> todas;
    while (todas.size() <= n) todas.push_back(new Spu((uint32_t)todas.size()));
    return *todas[n];
}

enum Retirada { RETIROU, VAZIA, DORMIR };

/* Pega o ponteiro do próximo item. Vazia: se `tarefa` não for -1, entra na lista de espera e pede para dormir.
 *
 * Quem chega agora deixa um item para cada tarefa já acordada (os `devidos`). Quem foi acordado só precisa que haja um
 * pronto: quem coloca reserva a vez da próxima tarefa um instante antes de publicar o item dela, e nesse instante a
 * conta dos devidos passa da dos prontos. */
Retirada pegar(Spu& s, uint32_t* ponteiro, int tarefa, bool acordado)
{
    for (;;) {
        s.ler(FILA);
        uint32_t w = s.meia(M_H3);
        if (acordado) w = mais(w, ATENDIDO);   /* o sinal já reservou um item para esta tarefa */
        const uint32_t devidos = dif30(contador(w, ACORDADO), contador(w, ATENDIDO));
        const uint32_t prontos = dif(s.meia(M_H4), s.meia(M_H5));
        const uint32_t andando = dif(s.meia(M_H1), s.meia(M_H4));
        const bool alguem_na_frente = contador(w, ENTROU) != contador(w, ACORDADO);
        const bool pode = acordado ? prontos > 0 : prontos > devidos && !alguem_na_frente;
        if (!pode || andando + devidos > 15) {
            if (tarefa < 0 || acordado) return VAZIA;
            const uint32_t c = contador(w, ENTROU);
            s.meia(0x32 + 2 * (c > 14 ? c - 15 : c), (uint32_t)tarefa);
            s.meia(M_H3, mais(w, ENTROU));
            if (s.gravar(FILA)) return DORMIR;
            continue;
        }
        *ponteiro = s.meia(M_H4);
        s.meia(M_H3, w);
        s.meia(M_H4, (*ponteiro + 1) % (2 * VAGAS));
        if (s.gravar(FILA)) return RETIROU;
    }
}

/* Avisa que o item foi lido e a vaga está livre. Pode acontecer fora de ordem. */
void liberar(Spu& s, uint32_t ponteiro)
{
    do {
        s.ler(FILA);
        uint32_t h1 = s.meia(M_H1);
        uint32_t bits = s.meia(M_H2) | (1u << (15 - dif(h1, ponteiro)));
        while (bits & 0x8000) {
            bits = (bits << 1) & 0xFFFF;
            h1 = (h1 + 1) % (2 * VAGAS);
        }
        s.meia(M_H1, h1);
        s.meia(M_H2, bits);
    } while (!s.gravar(FILA));
}

/* Espera o sinal, como cellSpursWaitSignal na SPU. Falso: em 10 segundos ninguém acordou a tarefa. */
bool dormir(Spu& s, int tarefa)
{
    const auto limite = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    const uint32_t onde = SINALIZADAS + (uint32_t)tarefa / 8;
    const uint8_t bit = (uint8_t)(0x80 >> (tarefa % 8));
    while (std::chrono::steady_clock::now() < limite) {
        s.ler(CONJUNTO);
        if (s.ctx->ls[onde] & bit) {
            s.ctx->ls[onde] &= (uint8_t)~bit;
            if (s.gravar(CONJUNTO)) return true;
        } else {
            std::this_thread::yield();
        }
    }
    return false;
}

void escrever_pedido(uint32_t ea, uint32_t numero)
{
    for (uint32_t i = 0; i < 8; i++) vm_write32(ea + 4 * i, numero * 8 + i);
}
bool pedido_certo(const uint32_t p[8])
{
    for (uint32_t i = 0; i < 8; i++)
        if (p[i] != p[0] + i) return false;
    return p[0] % 8 == 0;
}
void ler_vaga(uint32_t ponteiro, uint32_t p[8])
{
    for (uint32_t i = 0; i < 8; i++) p[i] = vm_read32(BUFFER + TAMANHO * (ponteiro % VAGAS) + 4 * i);
}

void testar_fila_criacao()
{
    secao("fila: criação e erros");
    const char* criar = "_cellSpursLFQueueInitialize";
    IGUAL(chamar(criar, {SPURS | 1, 0, BUFFER, TAMANHO, VAGAS, 3}), 0x80410911);
    IGUAL(chamar(criar, {SPURS | 1, FILA, 0, TAMANHO, VAGAS, 3}), 0x80410911);
    IGUAL(chamar(criar, {SPURS | 1, FILA + 0x40, BUFFER, TAMANHO, VAGAS, 3}), 0x80410910);
    IGUAL(chamar(criar, {SPURS | 1, FILA, BUFFER + 4, TAMANHO, VAGAS, 3}), 0x80410910);
    IGUAL(chamar(criar, {SPURS | 1, FILA, BUFFER, 24, VAGAS, 3}), 0x80410902);
    IGUAL(chamar(criar, {SPURS | 1, FILA, BUFFER, 0x4010, VAGAS, 3}), 0x80410902);
    IGUAL(chamar(criar, {SPURS | 1, FILA, BUFFER, TAMANHO, 0, 3}), 0x80410902);
    IGUAL(chamar(criar, {SPURS | 1, FILA, BUFFER, TAMANHO, VAGAS, 4}), 0x80410902);

    for (uint32_t o = 0; o < 128; o += 4) vm_write32(FILA + o, 0xCCCCCCCC);
    IGUAL(criar_fila(), 0);
    /* A linha que a biblioteca da Sony deixa para esta fila. */
    const uint32_t esperado[32] = {
        0, 0, 0, 0, TAMANHO, VAGAS, 0, BUFFER | 1, 0xFFFF0000, 3, 0xFFFFFFFF, 0, 0xFFFF0000, 0, 0, 0,
        0, 0, 0, 0, 0xFFFF0000, 0, 0, 0, 0, 0, 0, 0, 0, SPURS | 1, 0, 0,
    };
    for (uint32_t i = 0; i < 32; i++) IGUAL(vm_read32(FILA + 4 * i), esperado[i]);

    IGUAL(chamar("cellSpursLFQueueDetachLv2EventQueue", {FILA}), 0);
    IGUAL(chamar("cellSpursLFQueueDetachLv2EventQueue", {0}), 0x80410911);
    IGUAL(chamar("cellSpursLFQueueDetachLv2EventQueue", {FILA + 8}), 0x80410910);
}

void testar_fila_ordem()
{
    secao("fila: encher, esvaziar e dar a volta");
    const uint32_t pedido = DADOS + 0x500;
    const char* colocar = "_cellSpursLFQueuePushBody";
    IGUAL(chamar(colocar, {FILA + 4, pedido, 0}), 0x80410910);
    IGUAL(chamar(colocar, {0, pedido, 0}), 0x80410911);
    IGUAL(chamar(colocar, {FILA, 0, 0}), 0x80410911);

    IGUAL(criar_fila(), 0);
    uint32_t colocado = 0, retirado = 0;
    for (uint32_t i = 0; i < VAGAS; i++) {
        escrever_pedido(pedido, colocado++);
        IGUAL(chamar(colocar, {FILA, pedido, 0}), 0);
    }
    escrever_pedido(pedido, 9999);
    IGUAL(chamar(colocar, {FILA, pedido, 0}), CHEIA);   /* o código que o jogo compara */
    IGUAL(chamar(colocar, {FILA, pedido, 0}), CHEIA);

    /* Muitas voltas, com a fila quase cheia e quase vazia. */
    for (uint32_t volta = 0; volta < 200; volta++) {
        const uint32_t n = 1 + volta % VAGAS;
        for (uint32_t i = 0; i < n; i++) {
            uint32_t ponteiro = 0, p[8];
            IGUAL(pegar(spu(0), &ponteiro, -1, false), RETIROU);
            ler_vaga(ponteiro, p);
            CONFERIR(pedido_certo(p));
            IGUAL(p[0], 8 * retirado++);
            liberar(spu(0), ponteiro);
        }
        for (uint32_t i = 0; i < n; i++) {
            escrever_pedido(pedido, colocado++);
            IGUAL(chamar(colocar, {FILA, pedido, 0}), 0);
        }
        escrever_pedido(pedido, 9999);
        IGUAL(chamar(colocar, {FILA, pedido, 0}), CHEIA);
    }
    uint32_t ponteiro = 0, p[8];
    while (pegar(spu(0), &ponteiro, -1, false) == RETIROU) {
        ler_vaga(ponteiro, p);
        IGUAL(p[0], 8 * retirado++);
        liberar(spu(0), ponteiro);
    }
    IGUAL(retirado, colocado);

    /* Itens lidos fora de ordem só liberam a vaga quando os anteriores também foram lidos. */
    for (uint32_t i = 0; i < VAGAS; i++) IGUAL(chamar(colocar, {FILA, pedido, 0}), 0);
    uint32_t a = 0, b = 0;
    IGUAL(pegar(spu(0), &a, -1, false), RETIROU);
    IGUAL(pegar(spu(0), &b, -1, false), RETIROU);
    liberar(spu(0), b);
    IGUAL(chamar(colocar, {FILA, pedido, 0}), CHEIA);
    liberar(spu(0), a);
    IGUAL(chamar(colocar, {FILA, pedido, 0}), 0);
    IGUAL(chamar(colocar, {FILA, pedido, 0}), 0);
    IGUAL(chamar(colocar, {FILA, pedido, 0}), CHEIA);
}

void testar_fila_espera()
{
    secao("fila: esperar por uma vaga");
    const uint32_t pedido = DADOS + 0x540;
    IGUAL(criar_fila(), 0);
    escrever_pedido(pedido, 1);
    for (uint32_t i = 0; i < VAGAS; i++) IGUAL(chamar("_cellSpursLFQueuePushBody", {FILA, pedido, 3}), 0);
    std::atomic<bool> liberou{false};
    std::thread consumidor([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        uint32_t ponteiro = 0;
        if (pegar(spu(0), &ponteiro, -1, false) == RETIROU) {
            liberou = true;
            liberar(spu(0), ponteiro);
        }
    });
    IGUAL(chamar("_cellSpursLFQueuePushBody", {FILA, pedido, 3}), 0);   /* 3 é o valor que o jogo usa */
    CONFERIR(liberou.load());
    consumidor.join();
}

void testar_fila_sinal()
{
    secao("fila: acordar a tarefa que espera um pedido");
    criar_tarefas();
    IGUAL(criar_fila(), 0);
    const uint32_t pedido = DADOS + 0x580;
    uint32_t ponteiro = 0;
    IGUAL(pegar(spu(0), &ponteiro, 5, false), DORMIR);
    IGUAL(pegar(spu(0), &ponteiro, 9, false), DORMIR);
    escrever_pedido(pedido, 1);
    IGUAL(chamar("_cellSpursLFQueuePushBody", {FILA, pedido, 0}), 0);
    IGUAL(vm_read32(CONJUNTO + SINALIZADAS), 0x80000000u >> 5);   /* uma tarefa por pedido, na ordem de chegada */
    IGUAL(vm_read32(OUTRO_CONJUNTO + SINALIZADAS), 0);            /* a tarefa 5 do outro conjunto continua dormindo */
    IGUAL(pegar(spu(0), &ponteiro, -1, false), VAZIA);                    /* o pedido já é da tarefa 5: ninguém passa na frente */
    CONFERIR(dormir(spu(0), 5));
    IGUAL(pegar(spu(0), &ponteiro, 5, true), RETIROU);
    liberar(spu(0), ponteiro);
    IGUAL(chamar("_cellSpursLFQueuePushBody", {FILA, pedido, 0}), 0);
    IGUAL(vm_read32(CONJUNTO + SINALIZADAS), 0x80000000u >> 9);
    CONFERIR(dormir(spu(0), 9));
    IGUAL(pegar(spu(0), &ponteiro, 9, true), RETIROU);
    liberar(spu(0), ponteiro);
    IGUAL(chamar("_cellSpursLFQueuePushBody", {FILA, pedido, 0}), 0);
    IGUAL(vm_read32(CONJUNTO + SINALIZADAS), 0);                  /* ninguém dormindo: nenhum sinal */
}

/* Várias threads dos dois lados ao mesmo tempo. Cada pedido precisa chegar uma vez só, inteiro, e nenhuma tarefa pode
 * ficar dormindo com pedido na fila.
 *
 * Com `rajada`, cada thread coloca só essa quantidade e espera a fila esvaziar antes de continuar. Um sinal perdido
 * aparece logo: sem um pedido novo para acordar a tarefa, o último fica parado. */
void testar_fila_threads(uint32_t produtores, uint32_t consumidores, uint32_t por_produtor, uint32_t rajada)
{
    printf("== fila: %u threads colocando, %u tarefas retirando, %u pedidos", produtores, consumidores,
           produtores * por_produtor);
    printf(rajada ? ", em rajadas de %u\n" : "\n", produtores * rajada);
    fflush(stdout);
    criar_tarefas();   /* apaga também os sinais do teste anterior */
    IGUAL(criar_fila(), 0);
    const uint32_t total = produtores * por_produtor;
    std::vector<std::atomic<uint8_t>> vistos(total);
    std::atomic<uint32_t> retirados{0}, erros{0}, sonecas{0};
    std::atomic<bool> presa{false};

    std::vector<std::thread> threads;
    spu(consumidores);   /* cria todas antes, nesta thread */
    for (uint32_t c = 0; c < consumidores; c++)
        threads.emplace_back([&, c] {
            Spu& eu = spu(c);
            uint32_t semente = 12345 + c;
            while (retirados < total && !presa) {
                uint32_t ponteiro = 0;
                Retirada r = pegar(eu, &ponteiro, (int)c, false);
                if (r == DORMIR) {
                    sonecas++;
                    if (!dormir(eu, (int)c)) {
                        presa = true;
                        break;
                    }
                    if (retirados >= total) break;   /* acordada só para sair */
                    r = pegar(eu, &ponteiro, (int)c, true);
                }
                if (r != RETIROU) {
                    if (retirados < total) erros++;
                    continue;
                }
                uint32_t p[8];
                ler_vaga(ponteiro, p);
                if (!pedido_certo(p) || p[0] / 8 >= total || vistos[p[0] / 8]++) erros++;
                semente = semente * 1103515245 + 12345;
                if ((semente >> 16) % 8 == 0) std::this_thread::yield();   /* termina fora de ordem às vezes */
                liberar(eu, ponteiro);
                if (++retirados == total)
                    for (uint32_t t = 0; t < consumidores; t++) spu_taskset_signal_task(CONJUNTO, t);   /* para sair */
            }
        });
    static std::vector<Thread*> contextos;   /* o registro das reservas guarda o endereço deles até o fim */
    while (contextos.size() < produtores) contextos.push_back(new Thread(10 + (uint32_t)contextos.size()));
    for (uint32_t t = 0; t < produtores; t++)
        threads.emplace_back([&, t] {
            Thread& eu = *contextos[t];
            g_active_ctx = &eu.ctx;
            const uint32_t pedido = DADOS + 0x1000 + 0x40 * t;
            for (uint32_t i = 0; i < por_produtor && !presa; i++) {
                if (rajada && i % rajada == 0)
                    while (retirados < produtores * i && !presa) std::this_thread::yield();
                escrever_pedido(pedido, t * por_produtor + i);
                if (i % 3 == 0) {
                    uint32_t rc;
                    while ((rc = eu.chamar("_cellSpursLFQueuePushBody", {FILA, pedido, 0})) == CHEIA)
                        std::this_thread::yield();
                    if (rc) erros++;
                } else if (eu.chamar("_cellSpursLFQueuePushBody", {FILA, pedido, 3})) {
                    erros++;
                }
            }
            g_active_ctx = nullptr;
        });
    for (std::thread& t : threads) t.join();
    g_active_ctx = &principal().ctx;

    CONFERIR(!presa);
    IGUAL(erros.load(), 0);
    IGUAL(retirados.load(), total);
    uint32_t uma_vez = 0;
    for (auto& v : vistos) uma_vez += v == 1;
    IGUAL(uma_vez, total);
    IGUAL(vm_read32(OUTRO_CONJUNTO + SINALIZADAS), 0);
    printf("  %u vezes uma tarefa dormiu e foi acordada\n", sonecas.load());
}

/* ---------------------------------------------------------------------------
 * Encerrar as tarefas
 * -----------------------------------------------------------------------*/
constexpr uint32_t EXISTEM = 0x30;   /* no conjunto de tarefas: um bit por tarefa que ainda não terminou */
std::atomic<uint32_t> atendidos{0};

/* Uma tarefa de descompactação de mentira: atende pedidos para sempre, como a do jogo. Só sai daqui encerrada. */
void tarefa_eterna(spu_context* ctx)
{
    Spu& eu = spu(ctx->spu_id);
    const int numero = (int)ctx->spu_id - 1;
    bool acordada = false;
    for (;;) {
        uint32_t ponteiro = 0;
        const Retirada r = pegar(eu, &ponteiro, numero, acordada);
        acordada = false;
        if (r == RETIROU) {
            atendidos++;
            liberar(eu, ponteiro);
        } else if (r == DORMIR) {
            if (!dormir(eu, numero)) return;
            acordada = true;
        }
    }
}

void testar_encerrar()
{
    secao("tarefas: esperar todas terminarem");
    IGUAL(chamar("cellSpursShutdownTaskset", {0}), 0x80410911);
    IGUAL(chamar("cellSpursShutdownTaskset", {CONJUNTO + 8}), 0x80410910);
    IGUAL(chamar("cellSpursJoinTaskset", {0}), 0x80410911);
    IGUAL(chamar("cellSpursJoinTaskset", {CONJUNTO + 8}), 0x80410910);
    spurs_taskset_init(OUTRO_CONJUNTO, SPURS, 0, 0, 0x1900, 0, 0);
    IGUAL(chamar("cellSpursJoinTaskset", {OUTRO_CONJUNTO}), 0);   /* vazio: volta na hora */
    const uint32_t arg[4] = {DADOS, 0, 0, 0};
    for (uint32_t t : {0u, 77u}) spurs_taskset_add_task(OUTRO_CONJUNTO, t, 0, 0, arg, nullptr);
    std::atomic<int> terminaram{0};
    std::thread jogo([&] {
        for (uint32_t t : {0u, 77u}) {   /* a 77 fica na segunda metade dos 128 bits */
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            terminaram++;
            spurs_taskset_bitset_update(OUTRO_CONJUNTO + EXISTEM, t, 0);
        }
    });
    IGUAL(chamar("cellSpursShutdownTaskset", {OUTRO_CONJUNTO}), 0);   /* não usam a fila: terminam sozinhas */
    IGUAL(chamar("cellSpursJoinTaskset", {OUTRO_CONJUNTO}), 0);
    IGUAL(terminaram.load(), 2);
    jogo.join();

    /* O que o jogo faz a cada arquivo compactado, muitas vezes seguidas: fila e tarefas novas no mesmo endereço. */
    secao("tarefas: criar, usar e desligar 2000 vezes");
    const uint32_t pedido = DADOS + 0x700;
    uint32_t vivas = 0, sobraram = 0, perdidos = 0;
    for (uint32_t volta = 0; volta < 2000; volta++) {
        spurs_taskset_init(CONJUNTO, SPURS, 0, 0, 0x1900, 0, 0);
        if (criar_fila()) vivas++;
        const uint32_t fila[4] = {FILA, 0, 0, 0};
        std::vector<std::thread> tarefas;
        for (uint32_t t = 0; t < 3; t++) {
            spurs_taskset_add_task(CONJUNTO, t, 0, 0, fila, nullptr);
            spu_context* ctx = spu(1 + t).ctx;
            tarefas.emplace_back([ctx, t] {
                spu_run_with_halt(tarefa_eterna, ctx);
                spurs_taskset_bitset_update(CONJUNTO + EXISTEM, t, 0);   /* o ps3recomp faz isto quando uma termina */
            });
        }
        atendidos = 0;
        const uint32_t n = volta % 20;
        for (uint32_t i = 0; i < n; i++) {
            escrever_pedido(pedido, i);
            if (chamar("_cellSpursLFQueuePushBody", {FILA, pedido, 3})) perdidos++;
        }
        while (atendidos < n) std::this_thread::yield();
        if (volta % 4 == 0) std::this_thread::sleep_for(std::chrono::microseconds(200));   /* às vezes, já dormindo */
        chamar("cellSpursShutdownTaskset", {CONJUNTO});
        chamar("cellSpursJoinTaskset", {CONJUNTO});
        if (vm_read32(CONJUNTO + EXISTEM)) sobraram++;
        for (std::thread& t : tarefas) t.join();   /* trava aqui se alguma continuar viva */
        if (atendidos != n) perdidos++;
    }
    IGUAL(vivas, 0);
    IGUAL(sobraram, 0);
    IGUAL(perdidos, 0);
}

}  // namespace

/* A tabela das funções traduzidas, que viria do jogo. Aqui ela é vazia. */
extern "C" const func_entry function_table[] = {{0, nullptr, nullptr}};
extern "C" const uint64_t function_table_count = 0;

int main()
{
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (!stardust::reservar_memoria()) {
        printf("Não consegui reservar a memória do PS3.\n");
        return 1;
    }
    CONFERIR(((uintptr_t)vm_base & 0xFFFFFFFFu) == 0);   /* múltiplo de 4 GB */

    ps3_load_prx_modules();
    testar_registro();
    ppu_hle_init();
    ppu_sysprx_register();
    ppu_fs_register();
    lv2_init_syscalls();
    stardust::registrar_eventos_spu();
    testar_imports();
    testar_video();
    testar_psn();
    testar_sistema();
    testar_opcoes();
    testar_dump();
    testar_eventos_spu();
    testar_rede();
    testar_fila_criacao();
    testar_fila_ordem();
    testar_fila_espera();
    testar_fila_sinal();
    testar_fila_threads(1, 1, 60000, 0);
    testar_fila_threads(3, 3, 20000, 0);
    testar_fila_threads(4, 8, 15000, 0);
    testar_fila_threads(3, 2, 20000, 1);
    testar_fila_threads(4, 4, 20000, 2);
    testar_encerrar();

    printf("\n%d conferências, %d falha(s)\n", conferencias, falhas);
    return falhas ? 1 : 0;
}
