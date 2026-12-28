/*
 * O jogo é compilado para o nível x86-64-v3, com AVX2 e FMA: processadores da Intel de 2013 em diante e da AMD de 2015
 * em diante. Com essas instruções, uma multiplicação com soma do PS3 vira uma só instrução. Sem elas, é uma chamada à
 * biblioteca de matemática, muito mais lenta, e o jogo faz milhares por quadro.
 *
 * O CMakeLists.txt usa esta pergunta para escolher o nível, e o main.cpp, para não abrir o jogo num PC que não o tem.
 */
#pragma once

static inline void stardust_cpuid(unsigned folha, unsigned r[4])
{
    __asm__ volatile("cpuid" : "=a"(r[0]), "=b"(r[1]), "=c"(r[2]), "=d"(r[3]) : "a"(folha), "c"(0));
}

static inline int stardust_processador_v3(void)
{
    const unsigned NA_1 = 1u << 12 | 1u << 22 | 1u << 27 | 1u << 28 | 1u << 29;   /* FMA, MOVBE, OSXSAVE, AVX, F16C */
    const unsigned NA_7 = 1u << 3 | 1u << 5 | 1u << 8;                            /* BMI1, AVX2, BMI2 */
    unsigned r[4], baixo, alto;
    stardust_cpuid(0, r);
    if (r[0] < 7) return 0;
    stardust_cpuid(1, r);
    if ((r[2] & NA_1) != NA_1) return 0;
    __asm__ volatile("xgetbv" : "=a"(baixo), "=d"(alto) : "c"(0));
    if ((baixo & 6) != 6) return 0;   /* o sistema também precisa guardar os registradores de 256 bits */
    stardust_cpuid(7, r);
    if ((r[1] & NA_7) != NA_7) return 0;
    stardust_cpuid(0x80000001u, r);
    return (int)(r[2] >> 5 & 1);      /* LZCNT */
}
