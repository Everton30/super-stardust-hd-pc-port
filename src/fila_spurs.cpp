/*
 * A fila de descompactação (SPURS LFQueue), do lado da PPU, o processador principal.
 *
 * O jogo manda blocos compactados para a SPU por uma fila na memória: a PPU põe pedidos de 32 bytes e o programa
 * edgezlib_inflate, código do próprio jogo, retira. Os dois lados mexem na mesma linha de 128 bytes com operações
 * atômicas, então ela precisa ficar exatamente como a biblioteca da Sony (libsre) a deixaria. O ps3recomp não tem
 * _cellSpursLFQueuePushBody, e a _cellSpursLFQueueInitialize dele monta essa linha de outro jeito.
 *
 * Adaptado do port do Drakengard 3 (dod3-recomp: src/kernel/spurs_lfqueue.cpp e sre.h), que usa a mesma fila.
 * Copyright (c) 2026 soyjxck and the dod3-recomp contributors. Licença MIT: veja LICENCAS.md.
 * O que mudou: ficou só o tipo de fila deste jogo (ANY2ANY); saíram a comparação com a libsre e o atalho de
 * descompactação do Drakengard 3; o sinal vai só para a tarefa que usa a fila, e não para todos os conjuntos de tarefas;
 * e a espera com a fila cheia avisa no log se passar de 5 segundos. Os nomes do algoritmo continuam os do original, para
 * facilitar a comparação.
 *
 * A linha (128 bytes, alinhada em 128, tudo em big-endian):
 *
 *   +0x00  pop1: quatro palavras de 16 bits, m_h1 a m_h4     +0x08  push1: m_h5 a m_h8
 *            m_h1 até onde as retiradas terminaram, m_h4 onde começa a próxima; m_h5 e m_h8, o mesmo para as
 *            entradas. Os ponteiros andam em [0, 2 x depth); a vaga é o ponteiro módulo depth.
 *            m_h2 / m_h6: um bit para cada retirada / entrada que terminou fora de ordem.
 *            m_h3 / m_h7: três contadores módulo 30 de quem espera: bits 0-4 entraram, 5-9 atendidos,
 *            10-14 acordados.
 *   +0x10  tamanho do item    +0x14  depth, o número de vagas    +0x18  o buffer (o bit 0 marca ANY2ANY)
 *   +0x24  a direção (3 é ANY2ANY)    +0x28  porta de evento de quem espera na PPU
 *   +0x30  16 palavras: a partir de +0x32, quem espera para retirar    +0x50  o mesmo, para colocar
 *   +0x70  eaSignal: o dono da fila, por onde se acorda uma tarefa da SPU
 */
#include "fila_spurs.h"
#include "funcoes.h"

#include <stdio.h>
#include <stdlib.h>

#include <chrono>
#include <thread>

extern "C" {
/* Do ps3recomp: acorda uma tarefa da SPU e lista os conjuntos de tarefas de uma instância do SPURS. */
void spu_taskset_signal_task(uint32_t taskset_ea, uint32_t taskId);
int  spurs_tasksets_on(uint32_t spurs_ea, uint32_t* out, int max);
/* E a contagem de reservas abertas, uma opção de desempenho que vem desligada. */
extern int g_resv_open_active;
void ppu_resv_open_note(ppu_context* ctx, uint32_t ea);
}

namespace stardust {

std::atomic<uint32_t> fila_fechada{0};

namespace {

enum : uint32_t {
    SYNC_ERROR_AGAIN = 0x80410101,   /* fila cheia */
    TASK_ERROR_INVAL = 0x80410902,
    TASK_ERROR_ALIGN = 0x80410910,
    TASK_ERROR_NULL_POINTER = 0x80410911,
};

enum : uint32_t {
    L_POP1 = 0x00,
    L_PUSH1 = 0x08,
    L_SIZE = 0x10,
    L_DEPTH = 0x14,
    L_BUFFER = 0x18,
    L_DIRECTION = 0x24,
    L_POP_PORT = 0x28,
    L_POPPERS = 0x30,
    L_PUSHERS = 0x50,
    L_EA_SIGNAL = 0x70,
    DIR_ANY2ANY = 3,
};

/* A libsre para o programa quando a fila está num estado impossível. Aqui também: seguir adiante só esconderia o
 * defeito e corromperia os dados. */
[[noreturn]] void fila_quebrada(const char* motivo)
{
    fprintf(stderr, "[fila] ERRO: %s\n", motivo);
    fflush(stderr);
    abort();
}

/* ldarx e stdcx.: a leitura que reserva e a gravação que só vale se ninguém mexeu no meio. Passa pelo ps3recomp, que
 * é quem mantém isso separado das operações atômicas da SPU na mesma linha. */
uint64_t reserve64(ppu_context* ctx, uint32_t ea)
{
    if (g_resv_open_active) ppu_resv_open_note(ctx, ea);
    __atomic_store_n(&ctx->reserve_addr, (uint64_t)ea, __ATOMIC_RELAXED);
    PPU_FENCE(seq_cst);
    const uint64_t v = vm_read64(ea);
    ctx->reserve_value = v;
    return v;
}
bool commit64(ppu_context* ctx, uint32_t ea, uint64_t v)
{
    return __atomic_load_n(&ctx->reserve_addr, __ATOMIC_RELAXED) == ea && ppu_stdcx64(ea, ctx->reserve_value, v) != 0;
}
void lwsync() { PPU_FENCE(acq_rel); }

uint32_t shl32(uint32_t v, uint32_t by) { return (by & 0x3F) < 32 ? v << (by & 0x3F) : 0; }
uint32_t clz32(uint32_t v)
{
    uint32_t n = 0;
    for (uint32_t bit = 0x80000000u; bit && !(v & bit); bit >>= 1) n++;
    return n;
}

/* Os três contadores de quem espera, cada um módulo 30. */
uint32_t entered(uint32_t w) { return w & 0x1F; }
uint32_t served(uint32_t w) { return (w >> 5) & 0x1F; }
uint32_t woken(uint32_t w) { return (w >> 10) & 0x1F; }
uint32_t mod30(uint32_t a, uint32_t b) { return a >= b ? a - b : a - b + 30; }   /* a - b */
uint32_t with_woken(uint32_t w, uint32_t c) { return (w & ~(0x1Fu << 10)) | (c != 29 ? (c + 1) << 10 : 0); }

/* Quem espera deixa o seu número numa das 15 vagas depois da palavra em `list`. */
uint32_t waiter_id(uint32_t q, uint32_t list, uint32_t c)
{
    return vm_read16(q + list + 2 + 2 * (c > 14 ? c - 15 : c));
}

/* Quanto `to` está à frente de `from`, num anel de 2 x depth. */
uint32_t ahead(int32_t from, int32_t to, uint32_t depth)
{
    return to >= from ? (uint32_t)(to - from) : ((uint32_t)to + depth) - ((uint32_t)from - depth);
}

/* Acorda uma tarefa da SPU que espera um pedido desta fila.
 *
 * O dono da fila é uma instância do SPURS (bit 0 ligado), e quem espera deixa só o número da tarefa: no console, o resto
 * do número diz de qual conjunto ela é, mas o ps3recomp dá 0 a todos. O jogo tem dois conjuntos no mesmo SPURS, o da
 * descompactação e o das tarefas dele, e um sinal errado acordaria uma tarefa que espera outra coisa. A de
 * descompactação recebe o endereço da fila como argumento (edgeZlibCreateInflateTask, em 0x667568), e isso a
 * identifica. */
void send_signal(uint32_t q, uint32_t id)
{
    const uint32_t owner = vm_read32(q + L_EA_SIGNAL + 4), task = id & 0xFF;
    if ((owner & 0xF) != 1) {
        spu_taskset_signal_task(owner & ~0xFu, task);
        return;
    }
    uint32_t ts[64];
    int n = spurs_tasksets_on(owner & ~0xFu, ts, 64);
    if (n > 64) n = 64;
    for (int i = 0; i < n; i++)
        if (tarefa_usa_fila(ts[i], task, q)) {
            spu_taskset_signal_task(ts[i], task);
            return;
        }
    /* Com a fila fechando, é normal: a tarefa entrou na lista de espera e terminou antes do sinal. */
    if (fila_fechada != q)
        fprintf(stderr, "[fila] sinal sem destino: nenhuma tarefa %u usa a fila 0x%08X (%d conjuntos)\n", task, q, n);
}

/* Pega uma vaga (_cellSyncLFQueueGetPushPointer2). SYNC_ERROR_AGAIN: a fila está cheia, ou há entradas demais
 * terminando fora de ordem, ou alguém já espera a vez. */
uint32_t get_push_pointer2(ppu_context* ctx, uint32_t q, int32_t* pointer)
{
    const uint32_t depth = vm_read32(q + L_DEPTH);
    for (;;) {
        uint64_t push = reserve64(ctx, q + L_PUSH1);
        const uint64_t pop = vm_read64(q + L_POP1);
        const int32_t at = (int16_t)push;                          /* m_h8 */
        const int32_t popped = (int32_t)((pop >> 48) & 0xFFFF);    /* m_h1 */
        const int32_t pushed = (int32_t)((push >> 48) & 0xFFFF);   /* m_h5 */
        const uint32_t w = (uint32_t)(push >> 16) & 0xFFFF;        /* m_h7 */
        const uint32_t owed = mod30(woken(w), served(w));
        const bool full = (int32_t)depth <= (int32_t)(ahead(popped, at, depth) + owed);
        const bool marks_used = (int32_t)(ahead(pushed, at, depth) + owed) > 15;
        *pointer = at;
        if (full || marks_used || mod30(entered(w), woken(w)) != 0) return SYNC_ERROR_AGAIN;
        uint32_t next = (uint32_t)at + 1;
        if (!((int32_t)next < (int32_t)(depth << 1))) next = 0;
        push = (push & ~0xFFFFull) | (next & 0xFFFF);
        if (commit64(ctx, q + L_PUSH1, push)) return OK;
    }
}

/* Avisa que o item em `pointer` já está gravado (_cellSyncLFQueueCompletePushPointer2). m_h5 avança por todas as
 * entradas completas em ordem, e para cada uma acorda quem espera para retirar.
 *
 * Os contadores de quem coloca ficam em push1 e os de quem retira em pop1. Se há alguém a acordar para retirar, a
 * rotina recomeça com a reserva em pop1, grava pop1 e depois push1. Se push1 mudou no meio, quem já saiu da lista
 * continua fora (os números ficam em `ids`) e o resto é refeito. */
void complete_push_pointer2(ppu_context* ctx, uint32_t q, int32_t pointer)
{
    const uint32_t depth = vm_read32(q + L_DEPTH);
    uint32_t ids[64];
    uint32_t kept = 0;       /* números das voltas anteriores */
    uint32_t base = 0;       /* onde entram os desta volta */
    bool by_pop = false;     /* a reserva está em pop1 */
    for (;;) {
        uint64_t push, pop;
        if (!by_pop) {
            push = reserve64(ctx, q + L_PUSH1);
            lwsync();
            pop = vm_read64(q + L_POP1);
        } else {
            pop = reserve64(ctx, q + L_POP1);
            lwsync();
            push = vm_read64(q + L_PUSH1);
        }
        const uint64_t push_was = push;
        const int32_t pushed = (int32_t)((push >> 48) & 0xFFFF);   /* m_h5 */
        const int32_t popped = (int32_t)((pop >> 48) & 0xFFFF);    /* m_h1 */
        uint32_t wpop = (uint32_t)(pop >> 16) & 0xFFFF;            /* m_h3 */
        uint32_t wpush = (uint32_t)(push >> 16) & 0xFFFF;          /* m_h7 */
        int32_t pop_load = (int32_t)(ahead(popped, (int16_t)pop, depth) + mod30(woken(wpop), served(wpop)));
        int32_t push_load = (int32_t)(ahead(popped, (int16_t)push, depth) + mod30(woken(wpush), served(wpush)));
        uint32_t bits = ((uint32_t)(push >> 32) & 0xFFFF) | shl32(1, 15 - ahead(pushed, pointer, depth));
        const uint32_t n = clz32(~(bits | 0xFFFF0000u)) - 16;      /* entradas completas em ordem a partir de m_h5 */
        uint32_t next = (uint32_t)pushed + n;
        if ((int32_t)next >= (int32_t)(depth << 1)) next -= depth << 1;
        int32_t poppers = pop_load > 15 ? 0 : (int32_t)mod30(entered(wpop), woken(wpop));
        int32_t pushers = (int32_t)depth > push_load ? (int32_t)mod30(entered(wpush), woken(wpush)) : 0;
        push = (push & 0x0000FFFFFFFFFFFFull) | ((uint64_t)(next & 0xFFFF) << 48);
        push = (push & ~(0xFFFFull << 32)) | ((uint64_t)(shl32(bits, n) & 0xFFFF) << 32);

        uint32_t found = 0;
        bool take_pop = false;
        const auto keep_id = [&](uint32_t id) {
            if (base + found >= 62) fila_quebrada("mais tarefas para acordar do que a fila comporta");
            ids[base + found] = id;
        };
        for (uint32_t i = 0; i < n; i++) {
            const int32_t left = (int32_t)(n - 1 - i);
            if (!((int32_t)kept > left) && poppers != 0 && !(pop_load > 15)) {
                const uint32_t c = woken(wpop);
                keep_id(waiter_id(q, L_POPPERS, c));
                if (!by_pop) {
                    take_pop = true;
                    break;
                }
                wpop = with_woken(wpop, c);
                found++, pop_load++, poppers--;
            }
            if (pushers != 0 && push_load < (int32_t)depth) {
                const uint32_t c = woken(wpush);
                keep_id(waiter_id(q, L_PUSHERS, c));
                wpush = with_woken(wpush, c);
                found++, push_load++, pushers--;
            }
        }
        if (take_pop) {
            by_pop = true;
            continue;
        }
        push = (push & ~(0xFFFFull << 16)) | ((uint64_t)(wpush & 0xFFFF) << 16);
        pop = (pop & ~(0xFFFFull << 16)) | ((uint64_t)(wpop & 0xFFFF) << 16);
        if (!(by_pop ? commit64(ctx, q + L_POP1, pop) : commit64(ctx, q + L_PUSH1, push))) continue;
        kept += found;
        if (by_pop) {
            bool again = false;
            for (;;) {
                if (reserve64(ctx, q + L_PUSH1) != push_was) {
                    again = true;
                    break;
                }
                lwsync();
                if (vm_read16(q + L_POP1 + 4) != (wpop & 0xFFFF)) {
                    again = true;
                    break;
                }
                if (commit64(ctx, q + L_PUSH1, push)) break;
            }
            if (again) {
                base = kept;
                continue;
            }
        }
        for (uint32_t i = 0; i < kept; i++) {
            /* 0xFFFF seria uma thread da PPU dormindo numa porta de evento. Este port não deixa nenhuma dormir na fila:
             * quem coloca tenta de novo (abaixo), e só a SPU retira. */
            if ((ids[i] & 0xFF00) == 0xFF00) fila_quebrada("há uma thread da PPU dormindo na fila");
            send_signal(q, ids[i]);
        }
        return;
    }
}

/* Os erros de cellSync voltam ao jogo na faixa dos erros de tarefa do SPURS, como na libsre. */
uint32_t spurs_err(uint32_t sync_err) { return (sync_err & 0xFFu) | 0x80410900u; }

/* Os endereços em que o jogo já criou filas. Ele só tem uma, recriada no mesmo lugar a cada arquivo. */
std::atomic<uint32_t> filas[16];
void anotar_fila(uint32_t q, uint32_t depth, uint32_t size)
{
    for (std::atomic<uint32_t>& f : filas) {
        uint32_t livre = 0;
        if (f.compare_exchange_strong(livre, q)) {
            fprintf(stderr, "[fila] em 0x%08X: %u vagas de %u bytes\n", q, depth, size);
            return;
        }
        if (livre == q) return;
    }
    fprintf(stderr, "[fila] mais de 16 filas: a de 0x%08X não será fechada com as tarefas dela\n", q);
}

/* _cellSpursLFQueueInitialize(dono, fila, buffer, tamanho do item, vagas, direção) */
void lfq_initialize(ppu_context* ctx)
{
    const uint32_t owner = arg32(ctx, 0), q = arg32(ctx, 1), buf = arg32(ctx, 2);
    const uint32_t size = arg32(ctx, 3), depth = arg32(ctx, 4), dir = arg32(ctx, 5);

    if (!q || (size && !buf)) return responder(ctx, TASK_ERROR_NULL_POINTER);
    if ((q & 0x7F) || (buf & 0xF)) return responder(ctx, TASK_ERROR_ALIGN);
    if (size > 0x4000 || (size & 0xF) || !depth || depth > 0x7FFF || dir > DIR_ANY2ANY)
        return responder(ctx, TASK_ERROR_INVAL);
    if (dir != DIR_ANY2ANY) {
        fprintf(stderr, "[fila] direção %u não implementada: o Super Stardust HD só usa a 3 (ANY2ANY)\n", dir);
        return responder(ctx, TASK_ERROR_INVAL);
    }

    for (uint32_t o = 0; o < 128; o += 8) vm_write64(q + o, 0);
    vm_write32(q + L_SIZE, size);
    vm_write32(q + L_DEPTH, depth);
    vm_write64(q + L_BUFFER, (uint64_t)buf | 1);
    vm_write8(q + 0x20, 0xFF);
    vm_write8(q + 0x21, 0xFF);
    vm_write32(q + L_DIRECTION, dir);
    vm_write32(q + L_POP_PORT, 0xFFFFFFFFu);
    vm_write16(q + L_POPPERS, 0xFFFF);
    vm_write16(q + L_PUSHERS, 0xFFFF);
    vm_write64(q + L_EA_SIGNAL, owner);
    anotar_fila(q, depth, size);
    responder(ctx, OK);
}

/* Grava o item na vaga que `pos` escolheu e avisa que ele está pronto. `src` 0: um item em branco. */
void put_item(ppu_context* ctx, uint32_t q, int32_t pos, uint32_t src)
{
    const uint32_t size = vm_read32(q + L_SIZE), depth = vm_read32(q + L_DEPTH);
    /* O ponteiro vai até 2 x depth e a vaga é o resto. Quem recebe o aviso de "pronto" é o ponteiro, não a vaga. */
    const uint32_t vaga = pos >= (int32_t)depth ? (uint32_t)pos - depth : (uint32_t)pos;
    const uint32_t dst = ((uint32_t)vm_read64(q + L_BUFFER) & ~1u) + size * vaga;
    for (uint32_t o = 0; o < size; o += 4) vm_write32(dst + o, src ? vm_read32(src + o) : 0);
    complete_push_pointer2(ctx, q, pos);
}

/* _cellSpursLFQueuePushBody(fila, item, esperar)
 *
 * Com a fila cheia, a libsre põe a thread para dormir numa fila de eventos. O ps3recomp não cria essa fila de eventos
 * (cellSpursLFQueueAttachLv2EventQueue só responde "ok"), então quem espera tenta de novo até abrir uma vaga. */
void lfq_push_body(ppu_context* ctx)
{
    const uint32_t q = arg32(ctx, 0), src = arg32(ctx, 1);
    const bool esperar = arg32(ctx, 2) != 0;

    if (q & 0x7F) return responder(ctx, TASK_ERROR_ALIGN);
    if (!q || !src) return responder(ctx, TASK_ERROR_NULL_POINTER);

    using relogio = std::chrono::steady_clock;
    const auto inicio = relogio::now();
    bool avisou = false;
    int32_t pos = 0;
    uint32_t rc;
    for (unsigned tentativas = 0;; tentativas++) {
        rc = get_push_pointer2(ctx, q, &pos);
        if (rc != SYNC_ERROR_AGAIN || !esperar) break;
        if (tentativas < 64) {
            std::this_thread::yield();
            continue;
        }
        std::this_thread::sleep_for(std::chrono::microseconds(100));
        if (!avisou && relogio::now() - inicio > std::chrono::seconds(5)) {
            avisou = true;
            fprintf(stderr, "[fila] cheia há 5 segundos: a SPU não está retirando os pedidos de 0x%08X\n", q);
        }
    }
    if (rc) return responder(ctx, spurs_err(rc));
    put_item(ctx, q, pos, src);
    responder(ctx, OK);
}

/* cellSpursLFQueueDetachLv2EventQueue(fila): o par do Attach. Como o Attach não cria nada, não há o que desfazer. */
void lfq_detach(ppu_context* ctx)
{
    const uint32_t q = arg32(ctx, 0);
    if (!q) return responder(ctx, TASK_ERROR_NULL_POINTER);
    if (q & 0x7F) return responder(ctx, TASK_ERROR_ALIGN);
    responder(ctx, OK);
}

}  // namespace

bool fila_existe(uint32_t ea)
{
    for (const std::atomic<uint32_t>& f : filas)
        if (ea && f == ea) return true;
    return false;
}

/* No conjunto de tarefas (CellSpursTaskset): +0x30, um bit por tarefa que existe; +0x80, 48 bytes por tarefa, que
 * começam pelos argumentos dela. */
bool tarefa_usa_fila(uint32_t conjunto, uint32_t tarefa, uint32_t q)
{
    if (tarefa >= 128 || !(vm_read32(conjunto + 0x30 + 4 * (tarefa / 32)) & (0x80000000u >> (tarefa % 32)))) return false;
    return vm_read32(conjunto + 0x80 + 48 * tarefa) == q;
}

bool fila_acordar(ppu_context* ctx, uint32_t q)
{
    const uint32_t w = vm_read16(q + L_POP1 + 4);   /* m_h3 */
    int32_t pos = 0;
    if (entered(w) == woken(w) || get_push_pointer2(ctx, q, &pos) != OK) return false;
    put_item(ctx, q, pos, 0);
    return true;
}

void registrar_fila_spurs()
{
    registrar("_cellSpursLFQueueInitialize", lfq_initialize);
    registrar("_cellSpursLFQueuePushBody", lfq_push_body);
    registrar("cellSpursLFQueueDetachLv2EventQueue", lfq_detach);
}

}  // namespace stardust
