/*
 * PROJECT:     LiberNT CRT
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     User-mode i386 entry points of the portable math library
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <emmintrin.h>
#include <math.h>
#include <errno.h>
#include <stdint.h>
#include "sse2check.h"

double __cdecl __acrt_report_math_error(int type, char const* name, double arg1, double arg2, double retval, int error);
double __cdecl __libm_sse2_core_acos(double x);
double __cdecl __libm_x87_core_acos(double x);
double __cdecl __libm_sse2_core_cos(double x);
double __cdecl __libm_x87_core_cos(double x);
double __cdecl __libm_sse2_core_exp(double x);
double __cdecl __libm_x87_core_exp(double x);
double __cdecl __libm_sse2_core_log(double x);
double __cdecl __libm_x87_core_log(double x);
double __cdecl __libm_sse2_core_log10(double x);
double __cdecl __libm_x87_core_log10(double x);
double __cdecl __libm_sse2_core_sin(double x);
double __cdecl __libm_x87_core_sin(double x);
double __cdecl __libm_sse2_core_tan(double x);
double __cdecl __libm_x87_core_tan(double x);
double __cdecl __libm_sse2_core_pow(double x, double y);
double __cdecl __libm_x87_core_pow(double x, double y);
double __cdecl __libm_sse2_core_ldexp(double x, int exp);
double __cdecl __libm_x87_core_ldexp(double x, int exp);
double __cdecl __libm_sse2_core_j0(double x);
double __cdecl __libm_x87_core_j0(double x);
double __cdecl __libm_sse2_core_j1(double x);
double __cdecl __libm_x87_core_j1(double x);
double __cdecl __libm_sse2_core_y0(double x);
double __cdecl __libm_x87_core_y0(double x);
double __cdecl __libm_sse2_core_y1(double x);
double __cdecl __libm_x87_core_y1(double x);
double __cdecl __libm_sse2_core_jn(int n, double x);
double __cdecl __libm_x87_core_jn(int n, double x);
double __cdecl __libm_sse2_core_yn(int n, double x);
double __cdecl __libm_x87_core_yn(int n, double x);

double __cdecl acos(double x)
{
    if (__crt_have_sse2())
        return __libm_sse2_core_acos(x);
    return __libm_x87_core_acos(x);
}

double __cdecl cos(double x)
{
    if (__crt_have_sse2())
        return __libm_sse2_core_cos(x);
    return __libm_x87_core_cos(x);
}

double __cdecl exp(double x)
{
    if (__crt_have_sse2())
        return __libm_sse2_core_exp(x);
    return __libm_x87_core_exp(x);
}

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

double __cdecl _jn(int n, double x)
{
    if (__crt_have_sse2())
        return __libm_sse2_core_jn(n, x);
    return __libm_x87_core_jn(n, x);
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

double __cdecl _yn(int n, double x)
{
    if (__crt_have_sse2())
        return __libm_sse2_core_yn(n, x);
    return __libm_x87_core_yn(n, x);
}

double __cdecl ldexp(double x, int exp)
{
    if (__crt_have_sse2())
        return __libm_sse2_core_ldexp(x, exp);
    return __libm_x87_core_ldexp(x, exp);
}

double __cdecl log(double x)
{
    if (__crt_have_sse2())
        return __libm_sse2_core_log(x);
    return __libm_x87_core_log(x);
}

double __cdecl log10(double x)
{
    if (__crt_have_sse2())
        return __libm_sse2_core_log10(x);
    return __libm_x87_core_log10(x);
}

double __cdecl pow(double x, double y)
{
    if (__crt_have_sse2())
        return __libm_sse2_core_pow(x, y);
    return __libm_x87_core_pow(x, y);
}

double __cdecl sin(double x)
{
    if (__crt_have_sse2())
        return __libm_sse2_core_sin(x);
    return __libm_x87_core_sin(x);
}

#ifdef __GNUC__
__attribute__((__target__("sse2")))
#endif
double __cdecl __libm_sse2_core_sqrt(double x)
{
    __m128d Value = _mm_set_sd(x);

    return _mm_cvtsd_f64(_mm_sqrt_sd(Value, Value));
}

double __cdecl sqrt(double x)
{
    union { uint64_t i; double f; } Indefinite = { 0xfff8000000000000ULL };
    double Root;

    if (x < 0.0)
        return __acrt_report_math_error(_DOMAIN, "sqrt", x, 0.0, Indefinite.f, EDOM);
    if (__crt_have_sse2())
        return __libm_sse2_core_sqrt(x);
#ifdef _MSC_VER
    __asm fld x
    __asm fsqrt
    __asm fstp Root
#else
    __asm__("fsqrt" : "=t"(Root) : "0"(x));
#endif
    return Root;
}

double __cdecl tan(double x)
{
    if (__crt_have_sse2())
        return __libm_sse2_core_tan(x);
    return __libm_x87_core_tan(x);
}
