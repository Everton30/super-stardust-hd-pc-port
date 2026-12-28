/* Funções da PSN. Este port não se conecta: cada uma responde o que o jogo espera ouvir quando algo não está
 * disponível, em vez do "ok" padrão. */
#include "funcoes.h"

#include <stdio.h>
#include <string.h>

#include <string>

extern "C" {
/* Do ps3recomp. O texto, a função de retorno e os dados são endereços na memória do PS3. */
int32_t cellMsgDialogOpen2(uint32_t type, const char* msgString, void (*callback)(int32_t, void*), void* userdata,
                           void* extParam);
int32_t ps3_sysutil_language(void);
int     np_is_initialized(void);
extern void (*g_ps3_fs_host_path)(char* out, size_t cap, const char* guest);   /* onde o arquivo do PS3 está no PC */
}

namespace stardust {
namespace {

enum : uint32_t {
    NP_ERRO_NAO_INICIADA = 0x8002AA01,
    NP_ERRO_ARGUMENTO = 0x8002AA03,
    NP_ERRO_NAO_ENCONTRADO = 0x8002AA06,
    NP_ERRO_SEM_CONEXAO = 0x8002AA0C,
    DRM_ERRO_ARGUMENTO = 0x80029502,
    DRM_ERRO_SEM_LICENCA = 0x80029521,
};

/* Quantos bytes o arquivo tem, ou -1 se ele não existe. */
long tamanho_do_arquivo(const char* caminho)
{
    FILE* f = fopen(caminho, "rb");
    if (!f) return -1;
    fseek(f, 0, SEEK_END);
    const long tamanho = ftell(f);
    fclose(f);
    return tamanho;
}

/* O RPCS3 já abriu este .edat? Ele só consegue com a licença de quem comprou, e grava o que havia dentro num arquivo ao
 * lado, com .unedat no fim do nome. O tamanho desse arquivo está escrito no próprio .edat. */
bool licenca_aberta(const char* edat)
{
    unsigned char cabecalho[0x90];
    FILE* f = fopen(edat, "rb");
    if (!f) return false;
    const bool leu = fread(cabecalho, 1, sizeof cabecalho, f) == sizeof cabecalho;
    fclose(f);
    if (!leu || memcmp(cabecalho, "NPD", 4) != 0) return false;
    uint64_t tamanho = 0;
    for (size_t i = 0x88; i < 0x90; i++) tamanho = tamanho << 8 | cabecalho[i];
    const long aberto = tamanho_do_arquivo((std::string(edat) + ".unedat").c_str());
    return aberto >= 0 && (uint64_t)aberto == tamanho;
}

/* sceNpDrmIsAvailable(chave do jogo, arquivo)
 * O jogo completo e cada pacote extra têm um arquivo .edat, que só abre com a licença de quem comprou. O ps3recomp
 * responde "ok" sem olhar a licença. Este port não tem as chaves do PS3 para abrir o .edat: quem faz isso é o RPCS3, na
 * preparação do jogo. Sem o resultado dele, a resposta é "licença não encontrada", e o jogo fica na demonstração. */
void conferir_licenca(ppu_context* ctx)
{
    const uint32_t arquivo = arg32(ctx, 1);
    if (!arquivo) return responder(ctx, DRM_ERRO_ARGUMENTO);
    std::string nome;
    for (uint32_t i = 0; i < 256; i++) {
        const char letra = (char)vm_read8(arquivo + i);
        if (!letra) break;
        nome += letra;
    }
    char no_pc[1024] = "";
    if (g_ps3_fs_host_path) g_ps3_fs_host_path(no_pc, sizeof no_pc, nome.c_str());
    const bool tem = licenca_aberta(no_pc);
    fprintf(stderr, "[psn] %s: %s\n", nome.c_str(), tem ? "licença conferida" : "sem licença");
    responder(ctx, tem ? OK : (uint32_t)DRM_ERRO_SEM_LICENCA);
}

/* sceNpManagerGetEntitlementById(nome do pacote, dados)
 * O jogo pergunta por seis pacotes extras, um de cada vez. "Ok" quer dizer "comprado", então a resposta padrão do
 * ps3recomp liberaria os seis. Sem PSN não há como confirmar uma compra: a resposta é "não encontrado". */
void pacote_comprado(ppu_context* ctx)
{
    if (!np_is_initialized()) return responder(ctx, NP_ERRO_NAO_INICIADA);
    if (!arg32(ctx, 0)) return responder(ctx, NP_ERRO_ARGUMENTO);
    responder(ctx, NP_ERRO_NAO_ENCONTRADO);
}

/* sceNpCommerce2ExecuteStoreBrowse(tipo, produto, dados)
 * Fecharia o jogo e abriria a PS Store. */
void abrir_loja(ppu_context* ctx)
{
    fprintf(stderr, "[psn] o jogo pediu para abrir a PS Store: sem conexão\n");
    responder(ctx, NP_ERRO_SEM_CONEXAO);
}

/* cellMsgDialogOpenErrorCode(código, função de retorno, dados, reservado)
 * A janela de erro do sistema. O ps3recomp já tem a janela de mensagem comum: aqui só montamos o texto. Ele precisa
 * estar na memória do PS3, e fica na pilha da thread, abaixo do que o jogo está usando, como faria uma função
 * chamada por ele. */
void janela_de_erro(ppu_context* ctx)
{
    const uint32_t codigo = arg32(ctx, 0);
    const uint32_t retorno = arg32(ctx, 1), dados = arg32(ctx, 2), reservado = arg32(ctx, 3);

    const int32_t idioma = ps3_sysutil_language();
    const bool portugues = idioma == 7 || idioma == 17;   /* de Portugal e do Brasil */
    char texto[96];
    snprintf(texto, sizeof texto, portugues ? "Ocorreu um erro. (%08X)" : "An error has occurred. (%08X)", codigo);

    const uint32_t ea = ((uint32_t)ctx->gpr[1] - 0x400) & ~0xFu;
    for (size_t i = 0; i <= strlen(texto); i++) vm_write8(ea + (uint32_t)i, (uint8_t)texto[i]);

    const uint32_t ERRO_COM_BOTAO_OK = 0x20;
    const auto como_ponteiro = [](uint32_t endereco) { return (void*)(uintptr_t)endereco; };
    responder(ctx, (uint32_t)cellMsgDialogOpen2(ERRO_COM_BOTAO_OK, (const char*)como_ponteiro(ea),
                                                (void (*)(int32_t, void*))como_ponteiro(retorno),
                                                como_ponteiro(dados), como_ponteiro(reservado)));
}

}  // namespace

void registrar_psn()
{
    registrar("sceNpDrmIsAvailable", conferir_licenca);
    registrar("sceNpManagerGetEntitlementById", pacote_comprado);
    registrar("sceNpCommerce2ExecuteStoreBrowse", abrir_loja);
    registrar("cellMsgDialogOpenErrorCode", janela_de_erro);
}

}  // namespace stardust
