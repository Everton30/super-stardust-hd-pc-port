/*
 * Encerrar tarefas da SPU: cellSpursShutdownTaskset e cellSpursJoinTaskset.
 *
 * No console, desligar um conjunto de tarefas tira os processadores dele: quem dorme nunca mais roda, e o Join espera quem
 * ainda trabalha. O ps3recomp tem as duas funções, mas elas só respondem "ok". O jogo depende do efeito em dois lugares:
 *
 *   - a cada arquivo compactado, ele cria três tarefas de descompactação e depois desliga o conjunto (0x3A134C). Sem o
 *     desligamento, as tarefas antigas continuavam vivas e entravam na lista de espera da fila seguinte, que nasce no
 *     mesmo endereço. O sinal ia para elas, e o jogo travava depois de alguns arquivos;
 *   - nas tarefas do próprio jogo, o Join é a espera pelo resultado (0x5CA39C, 0x5CA6B8, 0x5CA8CC e 0x5CAA9C). Os cinco
 *     programas delas só trabalham e saem, nunca dormem, então basta esperar.
 *
 * No PC, cada tarefa é uma thread, e uma thread só pode ser encerrada por ela mesma. As de descompactação dormem na fila,
 * então: a fila é marcada como fechada, cada tarefa que dorme é acordada, e a primeira coisa que ela faz ao acordar é
 * gravar a linha da fila. O ps3recomp avisa o port de cada gravação dessas, na thread da tarefa, e ali ela termina, do
 * mesmo jeito que terminaria se o programa dela pedisse para sair.
 */
#include "funcoes.h"

#include "fila_spurs.h"
#include "spu_context.h"

#include <stdio.h>
#include <stdlib.h>

#include <chrono>
#include <mutex>
#include <thread>

extern "C" {
/* Do ps3recomp. O aviso é chamado depois de cada gravação atômica de uma SPU. spu_halt encerra a tarefa da thread. */
extern void (*g_spu_line_commit_hook2)(uint32_t linha);
void spu_halt(spu_context* ctx);
}

namespace stardust {
namespace {

enum : uint32_t {
    TASK_ERROR_ALIGN = 0x80410910,
    TASK_ERROR_NULL_POINTER = 0x80410911,
};

constexpr uint32_t TS_ENABLED = 0x30;   /* no conjunto de tarefas: um bit para cada tarefa que ainda não terminou */

void ao_gravar_linha(uint32_t linha)
{
    if (linha != fila_fechada.load(std::memory_order_acquire) || !linha) return;
    /* spu_halt só olha o contexto para escrever um diagnóstico, que não é o caso aqui. */
    static spu_context* const vazio = (spu_context*)calloc(1, sizeof(spu_context));
    spu_halt(vazio);
}

/* Espera sem gastar um processador à toa, e sem atrasar quem termina logo. */
class Espera {
public:
    void continuar(const char* o_que, uint32_t ea)
    {
        const auto passou = relogio::now() - inicio_;
        if (passou < std::chrono::milliseconds(2))
            std::this_thread::yield();
        else
            std::this_thread::sleep_for(std::chrono::microseconds(500));
        if (!avisou_ && passou > std::chrono::seconds(5)) {
            avisou_ = true;
            fprintf(stderr, "[tarefas] esperando há 5 segundos: %s 0x%08X\n", o_que, ea);
        }
    }

private:
    using relogio = std::chrono::steady_clock;
    relogio::time_point inicio_ = relogio::now();
    bool avisou_ = false;
};

/* A fila em que alguma tarefa do conjunto trabalha. 0: nenhuma. */
uint32_t fila_do_conjunto(uint32_t conjunto)
{
    for (uint32_t t = 0; t < 128; t++) {
        const uint32_t arg = vm_read32(conjunto + 0x80 + 48 * t);
        if (arg && fila_existe(arg) && tarefa_usa_fila(conjunto, t, arg)) return arg;
    }
    return 0;
}
bool alguma_usa_fila(uint32_t conjunto, uint32_t q)
{
    for (uint32_t t = 0; t < 128; t++)
        if (tarefa_usa_fila(conjunto, t, q)) return true;
    return false;
}

/* cellSpursShutdownTaskset(conjunto) */
void desligar_conjunto(ppu_context* ctx)
{
    const uint32_t conjunto = arg32(ctx, 0);
    if (!conjunto) return responder(ctx, TASK_ERROR_NULL_POINTER);
    if (conjunto & 0x7F) return responder(ctx, TASK_ERROR_ALIGN);

    static std::mutex uma_por_vez;
    std::lock_guard<std::mutex> trava(uma_por_vez);
    if (const uint32_t q = fila_do_conjunto(conjunto)) {
        fila_fechada = q;
        /* Uma tarefa que ainda trabalha termina o pedido dela e só então olha a fila, por isso a repetição. */
        for (Espera espera; alguma_usa_fila(conjunto, q);)
            if (!fila_acordar(ctx, q)) espera.continuar("uma tarefa que não larga a fila", q);
        fila_fechada = 0;
    }
    responder(ctx, OK);
}

/* cellSpursJoinTaskset(conjunto): só volta quando todas as tarefas terminaram. */
void esperar_conjunto(ppu_context* ctx)
{
    const uint32_t conjunto = arg32(ctx, 0);
    if (!conjunto) return responder(ctx, TASK_ERROR_NULL_POINTER);
    if (conjunto & 0x7F) return responder(ctx, TASK_ERROR_ALIGN);

    for (Espera espera; vm_read64(conjunto + TS_ENABLED) | vm_read64(conjunto + TS_ENABLED + 8);)
        espera.continuar("as tarefas do conjunto", conjunto);
    responder(ctx, OK);
}

}  // namespace

void registrar_tarefas_spu()
{
    g_spu_line_commit_hook2 = ao_gravar_linha;
    registrar("cellSpursShutdownTaskset", desligar_conjunto);
    registrar("cellSpursJoinTaskset", esperar_conjunto);
}

}  // namespace stardust
