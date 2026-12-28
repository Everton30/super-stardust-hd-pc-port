/* O que tarefas_spu.cpp precisa saber da fila de descompactação. */
#pragma once

#include "ppu_recomp.h"

#include <stdint.h>

#include <atomic>

namespace stardust {

/* A fila que está sendo encerrada com as tarefas dela, ou 0. */
extern std::atomic<uint32_t> fila_fechada;

/* `ea` é uma fila que o jogo criou? */
bool fila_existe(uint32_t ea);

/* A tarefa `tarefa` do conjunto `conjunto` existe e recebeu a fila `q` como primeiro argumento? */
bool tarefa_usa_fila(uint32_t conjunto, uint32_t tarefa, uint32_t q);

/* Acorda a próxima tarefa que dorme na fila, com um pedido em branco. Falso: ninguém dorme nela. */
bool fila_acordar(ppu_context* ctx, uint32_t q);

}  // namespace stardust
