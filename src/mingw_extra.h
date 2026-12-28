// Dois nomes do SDK da Microsoft que o desenho em D3D12 do ps3recomp usa e que o MinGW pode não ter. O CMakeLists.txt
// só inclui este arquivo quando eles faltam mesmo.
#ifndef MINGW_EXTRA_H
#define MINGW_EXTRA_H

static inline long ReadAcquire(const volatile long* p)
{
    return __atomic_load_n(p, __ATOMIC_ACQUIRE);
}

static inline void WriteRelease(volatile long* p, long valor)
{
    __atomic_store_n(p, valor, __ATOMIC_RELEASE);
}

#endif
