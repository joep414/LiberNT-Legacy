/*
 * PROJECT:     LiberNT Kernel-Mode Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the local APIC spurious vector returns to the interrupted code
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#include <kmt_test.h>

#define NDEBUG
#include <debug.h>

#define SPURIOUS_VECTOR 0xFF

#pragma pack(push, 1)
typedef struct _TEST_IDTR
{
    USHORT Limit;
    ULONG_PTR Base;
} TEST_IDTR;
#pragma pack(pop)

static
PUCHAR
GetVectorHandler(
    _In_ ULONG Vector)
{
    TEST_IDTR Idtr;
    PUCHAR Gate;
    ULONG_PTR Handler;
    const ULONG GateSize = sizeof(PVOID) == 8 ? 16 : 8;

    __sidt(&Idtr);
    if ((ULONG)Idtr.Limit + 1 < (Vector + 1) * GateSize)
        return NULL;

    Gate = (PUCHAR)Idtr.Base + Vector * GateSize;
    if (!(Gate[5] & 0x80))
        return NULL;

    Handler = *(PUSHORT)&Gate[0] | ((ULONG_PTR)*(PUSHORT)&Gate[6] << 16);
    if (sizeof(PVOID) == 8)
        Handler |= (ULONG_PTR)*(PULONG)&Gate[8] << 16 << 16;

    return (PUCHAR)Handler;
}

START_TEST(HalSpuriousVector)
{
    PUCHAR Handler;
    ULONG_PTR FlagsBefore, FlagsAfter;
    BOOLEAN FullWidth;

    Handler = GetVectorHandler(SPURIOUS_VECTOR);
    if (!Handler)
    {
        skip(FALSE, "No handler on vector 0x%x\n", SPURIOUS_VECTOR);
        return;
    }

    if (Handler[0] != 0xCF &&
        !(Handler[0] == 0x66 && Handler[1] == 0xCF) &&
        !(Handler[0] == 0x48 && Handler[1] == 0xCF))
    {
        skip(FALSE, "The vector 0x%x handler is not a bare interrupt return\n", SPURIOUS_VECTOR);
        return;
    }

    FullWidth = sizeof(PVOID) == 8 ? (Handler[0] == 0x48 && Handler[1] == 0xCF) : Handler[0] == 0xCF;
    ok(FullWidth, "Vector 0x%x returns with %02x %02x, not a %u-bit interrupt return\n",
       SPURIOUS_VECTOR, Handler[0], Handler[1], (ULONG)sizeof(PVOID) * 8);
    if (!FullWidth)
        return;

    FlagsBefore = __readeflags();
    __asm__ __volatile__("int $0xff" ::: "memory");
    FlagsAfter = __readeflags();
    ok_eq_ulongptr(FlagsAfter, FlagsBefore);
}
