/*
 * Rede, para o jogo sem internet.
 *
 * O ps3recomp tem um modo sem internet, mas cinco funções que o Super Stardust HD usa ficaram de fora e recebiam o "ok"
 * padrão. Em accept, isso quer dizer "alguém se conectou". Em send, quer dizer "enviei 0 bytes", e o jogo repetiria o
 * envio para sempre. Aqui elas respondem o que o PS3 responderia sem conexão.
 *
 * Com a opção PS3_NET_ONLINE do ps3recomp, quem responde são as funções de rede dele.
 */
#include "funcoes.h"

#include <stdlib.h>

extern "C" uint32_t sys_net_bnet_inet_addr(const char* cp);   /* ps3recomp: só lê o texto, não usa a rede */

namespace stardust {
namespace {

/* As três devolvem -1. O motivo, que o jogo lê em _sys_net_errno_loc, é sempre "agora não" no modo sem internet. */
void sem_conexao(ppu_context* ctx) { responder(ctx, 0xFFFFFFFF); }

/* listen(socket, fila): esperar conexões funciona, só não chega nenhuma. */
void escutar(ppu_context* ctx) { responder(ctx, OK); }

/* inet_addr(texto): "192.168.0.1" vira um número. É a única que não fala com a rede. */
void ler_endereco(ppu_context* ctx)
{
    responder(ctx, sys_net_bnet_inet_addr((const char*)(uintptr_t)arg32(ctx, 0)));
}

}  // namespace

void registrar_rede()
{
    if (getenv("PS3_NET_ONLINE")) return;
    registrar("accept", sem_conexao);
    registrar("connect", sem_conexao);
    registrar("send", sem_conexao);
    registrar("listen", escutar);
    registrar("inet_addr", ler_endereco);
}

}  // namespace stardust
