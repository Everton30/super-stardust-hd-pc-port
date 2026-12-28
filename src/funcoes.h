/*
 * As funções do PS3 que o Super Stardust HD usa e o ps3recomp não tem, ou responde de um jeito que não serve ao jogo.
 *
 * O jogo chama cada função do sistema por um número, o NID. ps3_load_prx_modules (funcoes.cpp) entrega estas ao
 * ps3recomp antes das dele, e a primeira registrada é a que vale.
 */
#pragma once

#include "ppu_recomp.h"

#include <stdint.h>

namespace stardust {

using Funcao = void (*)(ppu_context*);

/* Liga a função ao NID calculado a partir do nome. */
void registrar(const char* nome, Funcao funcao);

/* Os argumentos chegam nos registradores r3, r4, r5... */
inline uint32_t arg32(const ppu_context* ctx, int n) { return (uint32_t)ctx->gpr[3 + n]; }

/* A resposta volta em r3. Os erros do PS3 são números negativos de 32 bits, estendidos para 64. */
inline void responder(ppu_context* ctx, uint32_t valor) { ctx->gpr[3] = (uint64_t)(int64_t)(int32_t)valor; }

constexpr uint32_t OK = 0;

extern bool tv_de_1080p;   /* video.cpp: a TV que o jogo encontra é de 1080p, ou só vai até 720p */

void registrar_fila_spurs();   /* fila_spurs.cpp: a fila de descompactação (3 funções) */
void registrar_tarefas_spu();  /* tarefas_spu.cpp: encerrar tarefas da SPU (2 funções) */
void registrar_eventos_spu();  /* eventos_spu.cpp: a espera do som por trabalho (2 chamadas ao sistema) */
void registrar_video();        /* video.cpp: tela e modo 480p/576p (5 funções) */
void registrar_psn();          /* psn.cpp: licença, pacotes extras, loja e janela de erro (4 funções) */
void registrar_sistema();      /* sistema.cpp: inicialização, teclado, idioma e música (4 funções) */
void registrar_rede();         /* rede.cpp: o jogo sem internet (5 funções) */

}  // namespace stardust
