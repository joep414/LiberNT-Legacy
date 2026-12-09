/*
 * PROJECT:     LiberNT CRT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     User-mode i386 entry points of the Bessel functions of order zero and one
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <math.h>
#include "sse2check.h"

double __cdecl __libm_sse2_core_j0(double x);
double __cdecl __libm_x87_core_j0(double x);
double __cdecl __libm_sse2_core_j1(double x);
double __cdecl __libm_x87_core_j1(double x);
double __cdecl __libm_sse2_core_y0(double x);
double __cdecl __libm_x87_core_y0(double x);
double __cdecl __libm_sse2_core_y1(double x);
double __cdecl __libm_x87_core_y1(double x);

double __cdecl _j0(double x)
{
    if (__crt_have_sse2())
        return __libm_sse2_core_j0(x);
    return __libm_x87_core_j0(x);
}

double __cdecl _j1(double x)
{
    if (__crt_have_sse2())
        return __libm_sse2_core_j1(x);
    return __libm_x87_core_j1(x);
}

double __cdecl _y0(double x)
{
    if (__crt_have_sse2())
        return __libm_sse2_core_y0(x);
    return __libm_x87_core_y0(x);
}

double __cdecl _y1(double x)
{
    if (__crt_have_sse2())
        return __libm_sse2_core_y1(x);
    return __libm_x87_core_y1(x);
}
