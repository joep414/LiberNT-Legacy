/*
 * PROJECT:     LiberNT CRT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     i386 implementation of _set_statfp for CPUs with and without SSE2
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#include <stdint.h>
#include "sse2check.h"

void __cdecl x87_or_status(unsigned int Bits);

void _set_statfp(uintptr_t mask)
{
    unsigned short Environment[14];

    if (__crt_have_sse2())
    {
        unsigned int Csr;

#ifdef _MSC_VER
        __asm stmxcsr Csr
#else
        __asm__ __volatile__("stmxcsr %0" : "=m"(Csr));
#endif
        Csr |= (unsigned int)(mask & 0x3f);
#ifdef _MSC_VER
        __asm ldmxcsr Csr
#else
        __asm__ __volatile__("ldmxcsr %0" : : "m"(Csr));
#endif
        x87_or_status((unsigned int)mask & 0x3f);
        return;
    }

#ifdef _MSC_VER
    __asm fnstenv Environment
#else
    __asm__ __volatile__("fnstenv %0" : "=m"(Environment));
#endif
    Environment[2] |= (unsigned short)(mask & Environment[0] & 0x3f);
#ifdef _MSC_VER
    __asm fldenv Environment
#else
    __asm__ __volatile__("fldenv %0" : : "m"(Environment));
#endif
}
