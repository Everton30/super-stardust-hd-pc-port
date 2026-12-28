/*
 * Eventos para a SPU: é assim que o FMOD, que faz o som do jogo, recebe trabalho.
 *
 * No console, o jogo liga uma fila de eventos a uma thread de SPU e dá um número a ela (sys_spu_thread_bind_queue). Para
 * esperar um evento, o programa da SPU escreve esse número na caixa de saída e para com o código 0x110. O sistema espera
 * chegar um evento na fila, põe a resposta na caixa de entrada e deixa o programa continuar.
 *
 * Esta versão do ps3recomp não faz isso para programas traduzidos: a ligação só responde "ok", e a parada volta na hora,
 * sem evento nenhum. O FMOD ficava dando voltas para sempre, e o jogo travava ao abrir o primeiro arquivo de som.
 *
 * O CMake troca spu_stop por parar_spu nos programas de SPU traduzidos.
 */
/* Sem o funcoes.h: ele traz o ppu_recomp.h, que não combina com o cabeçalho das chamadas ao sistema. */
#include "lv2_syscall_table.h"
#include "spu_context.h"

#include <map>
#include <mutex>
#include <utility>

extern "C" {
int64_t sys_event_queue_receive(ppu_context* ctx);
void    spu_stop(spu_context* ctx);
void    parar_spu(spu_context* ctx);
}

namespace stardust {

void registrar_eventos_spu();

namespace {

constexpr uint32_t PARADA_RECEBER_EVENTO = 0x110;

std::mutex                                       g_trava;
std::map<std::pair<uint32_t, uint32_t>, uint32_t> g_filas;   /* (thread de SPU, número) -> fila */

/* sys_spu_thread_bind_queue(thread, fila, número) */
int64_t ligar_fila(ppu_context* ctx)
{
    const uint32_t thread = LV2_ARG_U32(ctx, 0), fila = LV2_ARG_U32(ctx, 1), numero = LV2_ARG_U32(ctx, 2);
    std::lock_guard<std::mutex> trava(g_trava);
    g_filas[{thread, numero}] = fila;
    return CELL_OK;
}

/* sys_spu_thread_unbind_queue(thread, número) */
int64_t desligar_fila(ppu_context* ctx)
{
    std::lock_guard<std::mutex> trava(g_trava);
    return g_filas.erase({LV2_ARG_U32(ctx, 0), LV2_ARG_U32(ctx, 1)}) ? CELL_OK : (int32_t)CELL_ESRCH;
}

uint32_t fila_da_thread(uint32_t thread, uint32_t numero)
{
    std::lock_guard<std::mutex> trava(g_trava);
    const auto achada = g_filas.find({thread, numero});
    return achada == g_filas.end() ? 0 : achada->second;
}

void receber_evento(spu_context* spu)
{
    const uint32_t fila = fila_da_thread(spu->spu_id, spu_channel_read(&spu->ch_out_mbox));

    /* A função de esperar é a mesma das threads comuns. O evento volta nos registradores r4 a r7. */
    ppu_context pedido = {};
    pedido.gpr[3] = fila;
    const uint32_t resposta = fila ? (uint32_t)sys_event_queue_receive(&pedido) : (uint32_t)CELL_EINVAL;

    spu->rcv_evt[0] = resposta;
    for (int i = 0; i < 3; i++) spu->rcv_evt[1 + i] = (uint32_t)pedido.gpr[5 + i];
    spu->rcv_evt_n = resposta == CELL_OK ? 4 : 1;   /* com erro, só o código dele */
    spu->rcv_evt_i = 0;
}

}  // namespace

void registrar_eventos_spu()
{
    LV2_REGISTER_SYSCALL(SYS_SPU_THREAD_BIND_QUEUE, ligar_fila);
    LV2_REGISTER_SYSCALL(SYS_SPU_THREAD_UNBIND_QUEUE, desligar_fila);
}

}  // namespace stardust

void parar_spu(spu_context* ctx)
{
    if (ctx->stop_code != stardust::PARADA_RECEBER_EVENTO) return spu_stop(ctx);
    stardust::receber_evento(ctx);
    ctx->status = SPU_STATUS_RUNNING;
}
