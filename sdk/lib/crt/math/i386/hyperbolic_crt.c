/*
 * PROJECT:     LiberNT CRT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     User-mode i386 entry points of the hyperbolic functions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <math.h>
#include "sse2check.h"

double __cdecl __libm_sse2_core_cosh(double x);
double __cdecl __libm_x87_core_cosh(double x);
float __cdecl __libm_sse2_core_coshf(float x);
float __cdecl __libm_x87_core_coshf(float x);
double __cdecl __libm_sse2_core_sinh(double x);
double __cdecl __libm_x87_core_sinh(double x);
float __cdecl __libm_sse2_core_sinhf(float x);
float __cdecl __libm_x87_core_sinhf(float x);
double __cdecl __libm_sse2_core_tanh(double x);
double __cdecl __libm_x87_core_tanh(double x);
float __cdecl __libm_sse2_core_tanhf(float x);
float __cdecl __libm_x87_core_tanhf(float x);

double __cdecl cosh(double x)
{
    if (__crt_have_sse2())
        return __libm_sse2_core_cosh(x);
    return __libm_x87_core_cosh(x);
}

float __cdecl coshf(float x)
{
    if (__crt_have_sse2())
        return __libm_sse2_core_coshf(x);
    return __libm_x87_core_coshf(x);
}

double __cdecl sinh(double x)
{
    if (__crt_have_sse2())
        return __libm_sse2_core_sinh(x);
    return __libm_x87_core_sinh(x);
}

float __cdecl sinhf(float x)
{
    if (__crt_have_sse2())
        return __libm_sse2_core_sinhf(x);
    return __libm_x87_core_sinhf(x);
}

double __cdecl tanh(double x)
{
    if (__crt_have_sse2())
        return __libm_sse2_core_tanh(x);
    return __libm_x87_core_tanh(x);
}

float __cdecl tanhf(float x)
{
    if (__crt_have_sse2())
        return __libm_sse2_core_tanhf(x);
    return __libm_x87_core_tanhf(x);
}
