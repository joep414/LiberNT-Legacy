/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The i386 FLOATOBJ comparisons order every pair of values like double does
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define FORCEINLINE static inline
#define APIENTRY __attribute__((stdcall))
#define TRUE 1
#define FALSE 0
#define MINLONG INT32_MIN

typedef int BOOL;
typedef int32_t LONG, *PLONG;
typedef uint32_t ULONG;
typedef struct { ULONG ul1, ul2; } FLOATOBJ;
typedef struct { LONG lMant, lExp; } EFLOAT_S;

BOOL APIENTRY FLOATOBJ_GreaterThan(FLOATOBJ *, FLOATOBJ *) __asm__("_FLOATOBJ_GreaterThan");
BOOL APIENTRY FLOATOBJ_LessThan(FLOATOBJ *, FLOATOBJ *) __asm__("_FLOATOBJ_LessThan");
BOOL APIENTRY FLOATOBJ_GreaterThanLong(FLOATOBJ *, LONG) __asm__("_FLOATOBJ_GreaterThanLong");
BOOL APIENTRY FLOATOBJ_LessThanLong(FLOATOBJ *, LONG) __asm__("_FLOATOBJ_LessThanLong");
void APIENTRY FLOATOBJ_SetLong(FLOATOBJ *, LONG) __asm__("_FLOATOBJ_SetLong");
void APIENTRY FLOATOBJ_DivLong(FLOATOBJ *, LONG) __asm__("_FLOATOBJ_DivLong");
void APIENTRY FLOATOBJ_Add(FLOATOBJ *, FLOATOBJ *) __asm__("_FLOATOBJ_Add");

static LONG EngMulDiv(LONG a, LONG b, LONG c)
{
    int64_t Product = (int64_t)a * b;

    return (LONG)((Product + (Product >= 0 ? c / 2 : -(c / 2))) / c);
}

#include "floatobj_compare.h"

static double Value(const FLOATOBJ *Float)
{
    return ldexp((double)(LONG)Float->ul1, (LONG)Float->ul2 - 32);
}

int main(int argc, char **argv)
{
    static const LONG Numerators[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 15, 16, 17, 60, 90, 119, 120, 1000, 32767 };
    static const LONG Divisors[] = { 1, 2, 10, 100, 1000 };
    FLOATOBJ Floats[2 * 20 * 5];
    unsigned int Count = 0, i, j;
    int Checks = 0, Failures = 0;
    LONG l, Rounded;

    for (i = 0; i < sizeof(Numerators) / sizeof(Numerators[0]); i++)
    {
        for (j = 0; j < 2 * sizeof(Divisors) / sizeof(Divisors[0]); j++)
        {
            FLOATOBJ_SetLong(&Floats[Count], j & 1 ? -Numerators[i] : Numerators[i]);
            if (Numerators[i] != 0)
                FLOATOBJ_DivLong(&Floats[Count], Divisors[j / 2]);
            Count++;
        }
    }

    if (argc > 1 && !strcmp(argv[1], "round"))
    {
        for (i = 0; i < Count; i++)
        {
            LONG Expected = (LONG)floor(Value(&Floats[i]) + 0.5);

            Checks++;
            if (!FLOATOBJ_bRoundToLong(&Floats[i], &Rounded) || Rounded != Expected)
            {
                printf("%g rounds to %d, expected %d\n", Value(&Floats[i]), Rounded, Expected);
                Failures++;
            }
        }
        for (l = -2000; l <= 2000; l++)
        {
            FLOATOBJ Float;

            FLOATOBJ_SetLong(&Float, l);
            Checks++;
            if (!FLOATOBJ_bRoundToLong(&Float, &Rounded) || Rounded != l)
                Failures++;
        }
    }
    else
    {
        for (i = 0; i < Count; i++)
        {
            for (j = 0; j < Count; j++)
            {
                double a = Value(&Floats[i]), b = Value(&Floats[j]);

                Checks += 2;
                if (!!FLOATOBJ_GreaterThan(&Floats[i], &Floats[j]) != (a > b))
                {
                    if (Failures++ < 10)
                        printf("%g > %g is wrong\n", a, b);
                }
                if (!!FLOATOBJ_LessThan(&Floats[i], &Floats[j]) != (a < b))
                {
                    if (Failures++ < 10)
                        printf("%g < %g is wrong\n", a, b);
                }
            }
            for (j = 0; j < 2 * sizeof(Numerators) / sizeof(Numerators[0]); j++)
            {
                l = j & 1 ? -Numerators[j / 2] : Numerators[j / 2];
                Checks += 2;
                Failures += !!FLOATOBJ_GreaterThanLong(&Floats[i], l) != (Value(&Floats[i]) > l);
                Failures += !!FLOATOBJ_LessThanLong(&Floats[i], l) != (Value(&Floats[i]) < l);
            }
        }
    }

    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
