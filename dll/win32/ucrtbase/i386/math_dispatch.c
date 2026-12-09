/*
 * PROJECT:     LiberNT ucrtbase.dll
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     32-bit entry points of the math functions built with and without SSE2
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <math.h>
#include "../../../../sdk/lib/crt/math/i386/sse2check.h"

double __cdecl __libm_sse2_core_asinh(double x);
double __cdecl __libm_x87_core_asinh(double x);
double __cdecl __libm_sse2_core_erf(double x);
double __cdecl __libm_x87_core_erf(double x);
double __cdecl __libm_sse2_core_erfc(double x);
double __cdecl __libm_x87_core_erfc(double x);
float __cdecl __libm_sse2_core_erff(float x);
float __cdecl __libm_x87_core_erff(float x);
float __cdecl __libm_sse2_core_erfcf(float x);
float __cdecl __libm_x87_core_erfcf(float x);
double __cdecl __libm_sse2_core_expm1(double x);
double __cdecl __libm_x87_core_expm1(double x);
float __cdecl __libm_sse2_core_expm1f(float x);
float __cdecl __libm_x87_core_expm1f(float x);

double __cdecl asinh(double x)
{
    if (__crt_have_sse2())
        return __libm_sse2_core_asinh(x);
    return __libm_x87_core_asinh(x);
}

double __cdecl erf(double x)
{
    if (__crt_have_sse2())
        return __libm_sse2_core_erf(x);
    return __libm_x87_core_erf(x);
}

double __cdecl erfc(double x)
{
    if (__crt_have_sse2())
        return __libm_sse2_core_erfc(x);
    return __libm_x87_core_erfc(x);
}

float __cdecl erff(float x)
{
    if (__crt_have_sse2())
        return __libm_sse2_core_erff(x);
    return __libm_x87_core_erff(x);
}

float __cdecl erfcf(float x)
{
    if (__crt_have_sse2())
        return __libm_sse2_core_erfcf(x);
    return __libm_x87_core_erfcf(x);
}

double __cdecl expm1(double x)
{
    if (__crt_have_sse2())
        return __libm_sse2_core_expm1(x);
    return __libm_x87_core_expm1(x);
}

float __cdecl expm1f(float x)
{
    if (__crt_have_sse2())
        return __libm_sse2_core_expm1f(x);
    return __libm_x87_core_expm1f(x);
}
