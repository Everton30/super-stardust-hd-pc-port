/* Funções do sistema: a inicialização, o teclado, as configurações do console e a música do jogador. */
#include "funcoes.h"

/* Do ps3recomp. */
extern "C" int32_t cellKbGetData(uint32_t port_no, void* data);
extern "C" int32_t cellSysutilGetSystemParamInt(int32_t id, uint32_t value_ea);

namespace stardust {
namespace {

/* sys_prx_register_library(biblioteca)
 * Oferece uma biblioteca do jogo a outros módulos. O Super Stardust HD não oferece nenhuma: o código de inicialização
 * só chama esta função se houver o que registrar. */
void registrar_biblioteca(ppu_context* ctx) { responder(ctx, OK); }

/* cellKbRead(porta, dados)
 * O ps3recomp tem esta leitura, mas com o nome cellKbGetData, que o PS3 não usa. Sem a ligação, o jogo recebia "ok" e
 * lia lixo como se fossem teclas. */
void ler_teclado(ppu_context* ctx)
{
    responder(ctx, (uint32_t)cellKbGetData(arg32(ctx, 0), (void*)(uintptr_t)arg32(ctx, 1)));
}

/* cellSysutilGetSystemParamInt(configuração, destino)
 * O português do Brasil só entrou no PS3 depois deste jogo: ele não reconhece o número e ficaria em inglês. Trocamos pelo
 * de Portugal, que é a tradução que o jogo tem. */
void configuracao_do_console(ppu_context* ctx)
{
    constexpr uint32_t IDIOMA = 0x0111, PORTUGUES_DE_PORTUGAL = 7, PORTUGUES_DO_BRASIL = 17;
    const uint32_t qual = arg32(ctx, 0), destino = arg32(ctx, 1);
    responder(ctx, (uint32_t)cellSysutilGetSystemParamInt((int32_t)qual, destino));
    if (qual == IDIOMA && destino && vm_read32(destino) == PORTUGUES_DO_BRASIL) vm_write32(destino, PORTUGUES_DE_PORTUGAL);
}

/* cellSysutilGetBgmPlaybackStatus(destino)
 * No PS3 dá para ouvir a própria música no lugar da música do jogo. O jogo pergunta se isso está acontecendo e, se
 * estiver, cala a dele. Aqui não há esse tocador: a resposta é sempre "parado", que no PS3 é o número 1. O ps3recomp
 * responde 0, que é "tocando", e o jogo ficava sem música. */
void musica_do_jogador(ppu_context* ctx)
{
    constexpr uint32_t ERRO_DE_PARAMETRO = 0x8002B101, TAMANHO = 32;
    constexpr uint8_t PARADO = 1;
    const uint32_t destino = arg32(ctx, 0);
    if (!destino) return responder(ctx, ERRO_DE_PARAMETRO);
    for (uint32_t i = 0; i < TAMANHO; i++) vm_write8(destino + i, i ? 0 : PARADO);
    responder(ctx, OK);
}

}  // namespace

void registrar_sistema()
{
    registrar("sys_prx_register_library", registrar_biblioteca);
    registrar("cellKbRead", ler_teclado);
    registrar("cellSysutilGetSystemParamInt", configuracao_do_console);
    registrar("cellSysutilGetBgmPlaybackStatus", musica_do_jogador);
}

}  // namespace stardust
