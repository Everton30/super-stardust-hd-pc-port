/*
 * A memória do PS3: os 4 GB de endereços que o jogo enxerga, reservados de uma vez.
 *
 * O começo precisa cair num múltiplo de 4 GB. O ps3recomp também faz a conta ao contrário, cortando um endereço do PC
 * para 32 bits, e só assim o resultado é o endereço do PS3.
 *
 * O ps3recomp também vigia as texturas: ele fecha para escrita as páginas onde elas estão, e o sistema avisa quando o
 * jogo muda uma. Sem isso, ele precisaria reler todas as texturas da cena em cada quadro para saber se mudaram, e esse
 * era o trabalho mais demorado do desenho.
 *
 * Adaptado do ps3recomp (templates/project/main.cpp e runtime/memory/vm.h).
 * Copyright (c) 2026 Ned Heller / sp00nznet. Licença MIT: veja LICENCAS.md.
 */
#include "memoria.h"

#include "ps3emu/vm_watch.h"

#include <stdint.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include "guest_arena.h"    /* ps3recomp: a mesma reserva, para Linux */
#include "win32_compat.h"   /* e os avisos de acesso negado, como os do Windows */
#endif

extern "C" {
uint8_t* vm_base = nullptr;    /* o ps3recomp inteiro usa este endereço */
extern uint32_t ppu_vm_size;   /* 0: todos os endereços são válidos, não precisa conferir */
}

namespace stardust {
namespace {

constexpr uint64_t ALINHAMENTO = 0x100000000ull;           /* 4 GB */
constexpr uint64_t TAMANHO = ALINHAMENTO + 0x10000ull;     /* mais 64 KB de folga no fim */

/* O sistema chama esta função quando um acesso à memória é negado. O acesso é repetido se ela resolver o motivo. */
LONG WINAPI acesso_negado(EXCEPTION_POINTERS* ep)
{
    if (ep->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION) return EXCEPTION_CONTINUE_SEARCH;
    const uintptr_t alvo = (uintptr_t)ep->ExceptionRecord->ExceptionInformation[1];
    const bool escrita = ep->ExceptionRecord->ExceptionInformation[0] == 1;

    /* O jogo mudou uma textura vigiada: fica anotado, e a página é aberta. */
    if (vm_watch_fault(alvo, escrita)) return EXCEPTION_CONTINUE_EXECUTION;
#ifdef _WIN32
    /* O Windows só entrega memória reservada depois de um pedido, feito aqui no primeiro acesso a cada bloco de 64 KB.
     * Só o que falta entregar é pedido, porque um pedido também abriria as páginas vigiadas. */
    const uintptr_t inicio = (uintptr_t)vm_base;
    if (!vm_base || alvo < inicio || alvo >= inicio + TAMANHO) return EXCEPTION_CONTINUE_SEARCH;
    MEMORY_BASIC_INFORMATION pagina;
    if (!VirtualQuery((void*)alvo, &pagina, sizeof pagina)) return EXCEPTION_CONTINUE_SEARCH;
    if (pagina.State == MEM_RESERVE)
        return vm_commit_reserved((void*)(alvo & ~(uintptr_t)0xFFFF), 0x10000) ? EXCEPTION_CONTINUE_EXECUTION
                                                                               : EXCEPTION_CONTINUE_SEARCH;
    /* Outra parte do jogo chegou antes e já resolveu: é só tentar de novo. Uma página fechada que ninguém vigia é aberta. */
    DWORD antes;
    if (pagina.State == MEM_COMMIT &&
        ((pagina.Protect & PAGE_READWRITE) || VirtualProtect((void*)alvo, 1, PAGE_READWRITE, &antes)))
        return EXCEPTION_CONTINUE_EXECUTION;
#endif
    return EXCEPTION_CONTINUE_SEARCH;
}

}  // namespace

bool reservar_memoria()
{
    if (vm_base) return true;
    AddVectoredExceptionHandler(1, acesso_negado);
#ifdef _WIN32
    /* O Windows não devolve só um pedaço de uma reserva. Então: reserva a mais, vê onde cai o múltiplo de 4 GB, solta
     * e reserva de novo exatamente ali. Outro programa pode ocupar o lugar no meio, por isso as tentativas. */
    for (int i = 0; i < 8 && !vm_base; i++) {
        void* sonda = VirtualAlloc(nullptr, (SIZE_T)(TAMANHO + ALINHAMENTO), MEM_RESERVE, PAGE_NOACCESS);
        if (!sonda) break;
        const uintptr_t inicio = ((uintptr_t)sonda + (uintptr_t)ALINHAMENTO - 1) & ~((uintptr_t)ALINHAMENTO - 1);
        VirtualFree(sonda, 0, MEM_RELEASE);
        vm_base = (uint8_t*)VirtualAlloc((void*)inicio, (SIZE_T)TAMANHO, MEM_RESERVE, PAGE_READWRITE);
    }
#else
    vm_base = guest_arena_map(TAMANHO);
#endif
    ppu_vm_size = 0;
    if (vm_base) vm_watch_init(vm_base, ALINHAMENTO);
    return vm_base != nullptr;
}

}  // namespace stardust
