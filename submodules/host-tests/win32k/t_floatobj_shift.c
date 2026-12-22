/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The i386 FLOATOBJ_IsLong and FLOATOBJ_GetFix take every mantissa and exponent
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define FORCEINLINE static inline

typedef int BOOL;
typedef int32_t LONG;
typedef uint32_t ULONG;
typedef struct { ULONG ul1, ul2; } FLOATOBJ;
typedef struct { LONG lMant, lExp; } EFLOAT_S;
typedef struct { const char *Name; FLOATOBJ Value; LONG Result; } TEST_CASE;

#include "floatobj_shift.h"

static int Check(LONG (*Function)(FLOATOBJ *), const TEST_CASE *Cases, unsigned int Count)
{
    unsigned int i;
    int Failures = 0;

    for (i = 0; i < Count; i++)
    {
        FLOATOBJ Value = Cases[i].Value;
        LONG Result = Function(&Value);

        if (Result != Cases[i].Result)
        {
            printf("%s: expected %d, got %d\n", Cases[i].Name, Cases[i].Result, Result);
            Failures++;
        }
    }

    return Failures != 0;
}

int main(int argc, char **argv)
{
    static const TEST_CASE IsLong[] =
    {
        { "0",      { 0x00000000, 0 },  1 },
        { "0.5",    { 0x40000000, 1 },  0 },
        { "1",      { 0x40000000, 2 },  1 },
        { "1.5",    { 0x60000000, 2 },  0 },
        { "3",      { 0x60000000, 3 },  1 },
        { "16",     { 0x40000000, 6 },  1 },
        { "-1",     { 0x80000000, 1 },  1 },
        { "-1.5",   { 0xA0000000, 2 },  0 },
        { "-3",     { 0xA0000000, 3 },  1 },
        { "2^30+1", { 0x40000001, 32 }, 1 },
        { "2^32",   { 0x40000000, 34 }, 0 },
    };
    static const TEST_CASE Fix[] =
    {
        { "0",     { 0x00000000, 0 },  0 },
        { "1",     { 0x40000000, 2 },  16 },
        { "1.5",   { 0x60000000, 2 },  24 },
        { "-1",    { 0x80000000, 1 },  -16 },
        { "-1.5",  { 0xA0000000, 2 },  -24 },
        { "2^26",  { 0x40000000, 28 }, 0x40000000 },
        { "-2^27", { 0x80000000, 28 }, INT32_MIN },
        { "2^27",  { 0x40000000, 29 }, INT32_MIN },
        { "-2^28", { 0x80000000, 29 }, 0 },
    };
    static const TEST_CASE Tiny[] =
    {
        { "1/32",   { 0x40000000, (ULONG)-3 },   0 },
        { "1/64",   { 0x40000000, (ULONG)-4 },   0 },
        { "-1/64",  { 0x80000000, (ULONG)-5 },   -1 },
        { "2^-100", { 0x40000000, (ULONG)-98 },  0 },
    };

    if (argc != 2)
        return 2;
    if (!strcmp(argv[1], "is_long"))
        return Check(FLOATOBJ_IsLong, IsLong, sizeof(IsLong) / sizeof(IsLong[0]));
    if (!strcmp(argv[1], "fix"))
        return Check(FLOATOBJ_GetFix, Fix, sizeof(Fix) / sizeof(Fix[0]));
    if (!strcmp(argv[1], "fix_tiny"))
        return Check(FLOATOBJ_GetFix, Tiny, sizeof(Tiny) / sizeof(Tiny[0]));
    return 2;
}
