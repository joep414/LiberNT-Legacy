/*
 * PROJECT:     LiberNT CRT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Lazy SSE2 feature detection for the i386 CRT math routines
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#pragma once

#if defined(_MSC_VER) && !defined(__clang__)
#include <intrin.h>
#endif

static int __crt_sse2_state;

static int __crt_have_sse2(void)
{
    int State = __crt_sse2_state;

    if (State == 0)
    {
#if defined(_MSC_VER) && !defined(__clang__)
        int Info[4];
        __cpuid(Info, 1);
        State = ((unsigned int)Info[3] & (1u << 26)) ? 1 : -1;
#else
        unsigned int Eax, Ebx, Ecx, Edx;
        __asm__ __volatile__("cpuid" : "=a"(Eax), "=b"(Ebx), "=c"(Ecx), "=d"(Edx) : "a"(1));
        State = (Edx & (1u << 26)) ? 1 : -1;
#endif
        __crt_sse2_state = State;
    }
    return State > 0;
}
