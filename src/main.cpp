/*
 * Super Stardust HD para PC, por Everton1989: o programa que abre o jogo.
 *
 * Adaptado do modelo de projeto do ps3recomp (templates/project/main.cpp).
 * Copyright (c) 2026 Ned Heller / sp00nznet. Licença MIT: veja LICENCAS.md.
 *
 * O ps3recomp faz o trabalho pesado. Aqui ficam as escolhas do port: onde está a pasta do jogo, as opções do jogador,
 * quem mostra a imagem e o relógio que faz o papel do chip gráfico do PS3.
 */
#include "ppu_recomp.h"     /* gerado pela tradução, precisa vir primeiro */
#include "win32_compat.h"   /* no Linux, o ps3recomp imita as funções do Windows usadas aqui */

#include "arquivos.h"
#include "funcoes.h"
#include "memoria.h"
#include "opcoes.h"
#include "processador.h"
#include "teclado.h"

#include "ps3emu/guest_host_thread.h"
#include "rsx_warmup.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include <algorithm>
#include <chrono>
#include <exception>
#include <filesystem>
#include <future>
#include <string>
#include <system_error>
#include <vector>

#ifdef _WIN32
#include <timeapi.h>
#endif

namespace fs = std::filesystem;

/* ---------------------------------------------------------------------------
 * O que vem do ps3recomp
 * -----------------------------------------------------------------------*/
extern "C" {
uint32_t ppu_load_elf(const char* path);   /* põe o EBOOT.ELF na memória e devolve por onde o jogo começa */
void     ppu_recomp_register(void);        /* gerado: liga cada endereço do jogo à função traduzida */
void     ps3_load_prx_modules(void);       /* funcoes.cpp: as funções deste port, antes das do ps3recomp */
void     ppu_hle_init(void);               /* as funções de sistema do ps3recomp */
void     ppu_sysprx_register(void);        /* o início de todo programa de PS3 */
void     ppu_fs_register(void);            /* arquivos */
void     lv2_init_syscalls(void);          /* chamadas ao núcleo do sistema */
int      ppu_run(uint32_t entry_opd, uint32_t stack_top);

void     cellGame_init_from_paramsfo(const char* sfo_path);   /* código e nome do jogo */
void     trophy_host_set_pack_dir(const char* dir);           /* onde procurar a pasta TROPDIR */
void     ps3_host_quit(const char* why);                      /* pede ao jogo para sair, como o "Sair do jogo" do PS3 */

extern const char* ppu_vfs_root;           /* a pasta que o jogo vê como /app_home */
extern uint32_t    g_ppu_main_stack_addr;
extern uint32_t    g_ppu_main_stack_size;
extern int         g_sys_process_exit_called;
extern int32_t     g_sys_process_exit_code;

/* Por aqui o ps3recomp chama funções do jogo: avisos do sistema e da troca de imagem. */
typedef void (*ps3_guest_caller_fn)(uint32_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t,
                                    uint64_t);
extern ps3_guest_caller_fn g_ps3_guest_caller;
uint64_t ppu_guest_call(uint32_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);

/* O lado da placa de vídeo no relógio. */
void     cellGcmTickVBlank(void);
void     cellGcmTickFlip(void);
int      cellGcm_take_flip_pending(void);
void     cellGcm_rsx_process_fifo(void);
void     cellGcm_fifo_kick_wait(unsigned ms);
unsigned cellGcm_flip_request_count(void);

/* Quem mostra a imagem: Direct3D 12 no Windows; no Linux, Vulkan, se for ligado, ou nada (só para testes). */
#if defined(_WIN32)
#define VIDEO(nome) rsx_d3d12_backend_##nome
#define VIDEO_NOME  "Direct3D 12"
#elif defined(PS3RECOMP_VULKAN_ENGINE_SDL)
#define VIDEO(nome) rsx_vulkan_engine_##nome
#define VIDEO_NOME  "Vulkan"
uint32_t cellGcmGetCurrentDisplayBufferId(void);
void     rsx_draw_engine_present_buffer(uint32_t buffer);
static void rsx_vulkan_engine_present(void) { rsx_draw_engine_present_buffer(cellGcmGetCurrentDisplayBufferId()); }
#else
#define VIDEO(nome) rsx_null_backend_##nome
#define VIDEO_NOME  "nenhuma (sem janela)"
#endif
int  VIDEO(init)(uint32_t w, uint32_t h, const char* title);
#ifndef PS3RECOMP_VULKAN_ENGINE_SDL
void VIDEO(present)(void);
#endif
int  VIDEO(pump_messages)(void);
}

namespace {

constexpr uint32_t PILHA_TOPO = 0x0FF00000u;      /* a pilha da thread principal, abaixo do programa */
constexpr uint32_t PILHA_TAMANHO = 0x00100000u;
constexpr uint32_t LARGURA = 1280, ALTURA = 720;
#ifdef _WIN32
constexpr const char* LUGAR_NENHUM = "NUL";
#else
constexpr const char* LUGAR_NENHUM = "/dev/null";
#endif

/* ---------------------------------------------------------------------------
 * A pasta do jogo
 * -----------------------------------------------------------------------*/

/* O programa do jogo, já aberto. Ele fica sempre dentro do port, mesmo com o dump em outro lugar. */
fs::path eboot_do_port(const fs::path& raiz) { return stardust::jogo_no_port(raiz) / "USRDIR" / "EBOOT.ELF"; }

fs::path procurar_raiz(int argc, char** argv)
{
    std::vector<fs::path> lugares;
    if (argc > 1) {
        lugares.push_back(fs::path(argv[1]));
    } else {
        std::error_code ec;
        const fs::path programa = fs::absolute(fs::path(argv[0]), ec).parent_path();
        lugares = {fs::path("jogo"), programa / "jogo", programa.parent_path() / "jogo"};
    }
    for (const fs::path& raiz : lugares) {
        std::error_code ec;
        if (fs::is_regular_file(eboot_do_port(raiz), ec)) return fs::absolute(raiz, ec);
    }
    fprintf(stderr, "Não achei o jogo. Procurei em:\n");
    for (const fs::path& raiz : lugares) fprintf(stderr, "  %s\n", stardust::em_utf8(eboot_do_port(raiz)).c_str());
    fprintf(stderr, "Veja jogo/LEIA-ME.txt para saber o que copiar.\n");
    return {};
}

void definir(const char* nome, const std::string& valor) { stardust::definir(nome, valor.c_str()); }

/* O que o jogador escolheu no launcher vira opção do ps3recomp. `port` é a pasta que tem a pasta "jogo". */
stardust::Opcoes aplicar_opcoes(const fs::path& port)
{
    const char* outro = getenv("STARDUST_INI");
    const stardust::Opcoes o = stardust::ler_opcoes(outro ? fs::path(outro) : port / "stardust.ini");
    definir("RSX_SCALE", std::to_string(stardust::escala(o)));
    definir("RSX_DISPLAY", o.tela_cheia ? "fullscreen" : o.sem_borda ? "borderless" : "windowed");
    if (o.fsr1) definir("RSX_UPSCALE", "fsr");
    stardust::tv_de_1080p = stardust::altura_no_ps3(o) == 1080;

    /* Os shaders do jogo são traduzidos para os da placa de vídeo na primeira vez que aparecem. O que já foi feito fica
     * guardado aqui, e a próxima sessão começa preparando tudo o que está na lista. */
    std::error_code ec;
    const fs::path cache = port / "cache";
    fs::create_directories(cache, ec);
    definir("PS3RECOMP_DXBC_CACHE", cache.generic_string());    /* Windows */
    definir("PS3RECOMP_SPIRV_CACHE", cache.generic_string());   /* Linux */
    rsx_warmup_set_blocking(o.carregar_shaders);
    fprintf(stderr, "[port] imagem de %dp, FSR 1 %s, tela: %s\n", o.altura, o.fsr1 ? "ligado" : "desligado", getenv("RSX_DISPLAY"));
    return o;
}

/* Espera os shaders da lista ficarem prontos. Sem lista, volta na hora. */
void esperar_shaders()
{
    rsx_warmup_state s;
    int mostrado = -1;
    while (rsx_warmup_progress(&s) && s.running) {
        const int parte = s.total ? (int)((s.built + s.failed) * 10 / s.total) : 0;
        if (parte != mostrado) fprintf(stderr, "[port] preparando shaders: %u de %u\n", s.built + s.failed, s.total);
        mostrado = parte;
        Sleep(10);
    }
    if (mostrado >= 0) fprintf(stderr, "[port] shaders prontos: %u\n", s.built);
}

/* ---------------------------------------------------------------------------
 * O relógio de imagem
 * -----------------------------------------------------------------------*/
volatile LONG g_quadros = 0;
std::promise<void>& g_video_aberto = *new std::promise<void>;   /* nunca é apagada: veja Partida */

void mostrar_quadro()
{
    VIDEO(present)();
    InterlockedIncrement(&g_quadros);
}

/* No console, a placa de vídeo avisa o jogo 59,94 vezes por segundo, como uma TV, e é isso que faz o jogo andar. Aqui o
 * aviso sai desta thread, pelo tempo real e não pela demora em mostrar a imagem: uma janela minimizada não pode frear o
 * jogo. O modelo do ps3recomp avisa a cada 16 ms, contados pelo relógio comum do Windows. Isso dá 62,5 por segundo: o
 * jogo ficaria 4% mais rápido, e com trancos. */
using Relogio = std::chrono::steady_clock;
constexpr auto ENTRE_AVISOS = std::chrono::nanoseconds(16'683'333);

DWORD WINAPI relogio(LPVOID)
{
    if (VIDEO(init)(LARGURA, ALTURA, "Super Stardust HD - Everton1989") != 0) {
        /* Sem a placa de vídeo, o jogo ficaria esperando por ela para sempre. */
        fprintf(stderr, "Não consegui abrir o vídeo (%s). Atualize o driver da placa de vídeo e tente de novo.\n",
                VIDEO_NOME);
        fflush(stdout);
        fflush(stderr);
        _Exit(1);
    }
    fprintf(stderr, "[video] saída: %s\n", VIDEO_NOME);
    g_video_aberto.set_value();

    bool      janela = true;
    unsigned  ultima_troca = 0;
    Relogio::time_point proximo = Relogio::now();
    for (;;) {
        /* Até 4 ms, ou menos se o jogo pedir pressa ou se estiver quase na hora do próximo aviso. */
        const long long falta = std::chrono::duration_cast<std::chrono::milliseconds>(proximo - Relogio::now()).count();
        cellGcm_fifo_kick_wait((unsigned)std::clamp(falta, 0LL, 4LL));
        const Relogio::time_point agora = Relogio::now();

        int avisos = 0;
        while (agora >= proximo && avisos < 240) {
            cellGcmTickVBlank();
            cellGcmTickFlip();
            /* Primeiro mostra o quadro pronto, depois lê mais comandos. Na ordem contrária, o jogo já teria começado a
             * desenhar o quadro seguinte por cima. */
            if (janela && cellGcm_take_flip_pending()) {
                mostrar_quadro();
                ultima_troca = cellGcm_flip_request_count();
            }
            if (janela) cellGcm_rsx_process_fifo();
            proximo += ENTRE_AVISOS;
            avisos++;
        }
        if (avisos >= 240) proximo = agora;   /* ficou muito para trás (PC suspenso, por exemplo): recomeça daqui */
        if (!janela) continue;                /* fechada: os avisos continuam até o jogo salvar e sair */

        /* O jogo espera respostas da placa de vídeo várias vezes por quadro. Lê os comandos também entre os avisos. */
        if (cellGcm_take_flip_pending()) {
            mostrar_quadro();
            ultima_troca = cellGcm_flip_request_count();
        }
        cellGcm_rsx_process_fifo();

        if (VIDEO(pump_messages)() != 0) {
            janela = false;
            ps3_host_quit("janela fechada");
            continue;
        }
        const unsigned trocas = cellGcm_flip_request_count();
        if (trocas != ultima_troca) {
            mostrar_quadro();
            ultima_troca = trocas;
        } else if (trocas == 0) {
            VIDEO(present)();   /* antes do primeiro quadro, para a janela não ficar em branco */
        }
    }
    return 0;
}

void chamar_jogo(uint32_t opd, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5,
                 uint64_t a6, uint64_t a7)
{
    ppu_guest_call(opd, a0, a1, a2, a3, a4, a5, a6, a7);
}

/* A thread principal do jogo. Cada função traduzida que chama outra usa um pedaço da pilha do PC, e o 1 MB que o
 * Windows dá a um programa não basta. O ps3recomp abre esta com 256 MB, o mesmo que dá às outras threads do jogo.
 *
 * O programa costuma terminar por exit(), chamado por outra thread, com main() ainda esperando o fim da partida. Por
 * isso ela nunca é apagada: main() acordaria com um erro no meio da saída. */
struct Partida {
    uint32_t entrada;
    std::promise<int> fim;
};
void jogar(void* p)
{
    Partida* partida = static_cast<Partida*>(p);
    partida->fim.set_value(ppu_run(partida->entrada, PILHA_TOPO));
}

}  // namespace

/* Quantos quadros do jogo já apareceram. Usado pelos testes. */
extern "C" unsigned ppu_boot_frames_presented(void) { return (unsigned)g_quadros; }

int main(int argc, char** argv)
{
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);        /* acentos no terminal */
    setvbuf(stdout, NULL, _IONBF, 0);   /* não perder as últimas linhas do log se o programa cair */
    timeBeginPeriod(1);                 /* esperas de 1 ms. O padrão do Windows é 15,6 ms */
#endif
    fprintf(stderr, "Super Stardust HD para PC, por Everton1989\n");
#ifdef STARDUST_V3
    if (!stardust_processador_v3()) {
        fprintf(stderr, "O jogo foi preparado em outro PC, e o processador deste não tem AVX2 e FMA. Apague as pastas "
                        "build e bin e aperte JOGAR no launcher.\n");
        return 1;
    }
#endif
    /* O ps3recomp conta em stdout tudo o que faz, mais de cem linhas por segundo. O que interessa ao jogador, e os
     * erros, saem em stderr. Para ver o resto: STARDUST_LOG=1. */
    if (!getenv("STARDUST_LOG")) (void)!freopen(LUGAR_NENHUM, "w", stdout);

    static std::string usrdir;
    std::string eboot;
    stardust::Opcoes opcoes;
    try {
        const fs::path raiz = procurar_raiz(argc, argv);
        if (raiz.empty()) return 2;
        const fs::path dump = stardust::usar_dump(raiz);
        fprintf(stderr, "[port] pasta do jogo: %s\n", stardust::em_utf8(dump).c_str());
        const std::string jogo = dump.generic_string();
        eboot = eboot_do_port(raiz).generic_string();

        definir("PS3_VERBOSE", "0");   /* sem isto, um log em arquivo recebe milhares de linhas por segundo */

        /* O ps3recomp lê estas opções no primeiro acesso a arquivo, então elas vêm antes de tudo. */
        usrdir = jogo + "/USRDIR";
        definir("PS3_HDD0_ROOT", (raiz / "dev_hdd0").generic_string());
        definir("PS3_VFS_ROOT", usrdir);
        definir("PS3_GAMEDATA_ROOT", raiz.generic_string());   /* saves em dev_hdd0/home, troféus em trophies */
        definir("PS3_BOOT_PATH", std::string("/dev_hdd0/game/") + stardust::CODIGO + "/USRDIR/EBOOT.BIN");   /* o jogo se vê aqui */
        ppu_vfs_root = usrdir.c_str();
        cellGame_init_from_paramsfo((jogo + "/PARAM.SFO").c_str());
        trophy_host_set_pack_dir(jogo.c_str());
        opcoes = aplicar_opcoes(raiz.parent_path());
    } catch (const std::exception&) {
        fprintf(stderr, "O caminho da pasta do jogo tem letras que o programa não consegue abrir. Use uma pasta com "
                        "nome simples, como C:/Jogos/SuperStardustHD.\n");
        return 2;
    }

    if (!stardust::reservar_memoria()) {
        fprintf(stderr, "Não consegui reservar 4 GB de endereços para a memória do PS3.\n");
        return 1;
    }
    const uint32_t entrada = ppu_load_elf(eboot.c_str());
    if (!entrada) {
        fprintf(stderr, "O EBOOT.ELF não abriu. Confira com ferramentas/conferir_eboot.py.\n");
        return 1;
    }

    ppu_recomp_register();
    ps3_load_prx_modules();   /* a primeira função registrada é a que vale: as do port vêm antes */
    ppu_hle_init();
    ppu_sysprx_register();
    ppu_fs_register();
    lv2_init_syscalls();
    stardust::registrar_eventos_spu();   /* depois, porque aqui a última registrada é a que vale */
    stardust::ligar_teclado();

    g_ps3_guest_caller = chamar_jogo;
    CreateThread(NULL, 4u * 1024 * 1024, relogio, NULL, 0, NULL);
    if (opcoes.carregar_shaders) {
        g_video_aberto.get_future().wait();
        esperar_shaders();
    }

    g_ppu_main_stack_addr = PILHA_TOPO - PILHA_TAMANHO;
    g_ppu_main_stack_size = PILHA_TAMANHO;
    fprintf(stderr, "[port] começando o jogo em 0x%08X\n", entrada);
    Partida* partida = new Partida{entrada, {}};
    if (ps3_guest_host_thread_start(jogar, partida) != 0) {
        fprintf(stderr, "Não consegui abrir a thread principal do jogo.\n");
        return 1;
    }
    const int rc = partida->fim.get_future().get();

    /* Um jogo que sai do jeito normal termina dentro de sys_process_exit e não chega aqui. */
    fprintf(stderr, "[port] o jogo voltou para o início do programa (%d)\n", rc);
    return g_sys_process_exit_called ? (int)g_sys_process_exit_code : 0;
}
