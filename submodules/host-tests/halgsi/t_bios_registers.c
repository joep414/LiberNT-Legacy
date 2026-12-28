/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A BIOS call through the HAL hands every register of its caller to the BIOS and back
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "hal/halx86/generic/x86bios.c"
#include <hostrt.h>

static UCHAR Memory[0x100000];
static ULONG Steps;

VOID NTAPI Fast486Initialize(PFAST486_STATE State, FAST486_MEM_READ_PROC MemReadCallback,
                             FAST486_MEM_WRITE_PROC MemWriteCallback, FAST486_IO_READ_PROC IoReadCallback,
                             FAST486_IO_WRITE_PROC IoWriteCallback, FAST486_BOP_PROC BopCallback,
                             FAST486_INT_ACK_PROC IntAckCallback, FAST486_FPU_PROC FpuCallback, PULONG Tlb)
{
    RtlZeroMemory(State, sizeof(*State));
}

VOID NTAPI Fast486SetSegment(PFAST486_STATE State, FAST486_SEG_REGS Segment, USHORT Selector)
{
    State->SegmentRegs[Segment].Selector = Selector;
}

VOID NTAPI Fast486SetStack(PFAST486_STATE State, USHORT Segment, ULONG Offset)
{
    State->GeneralRegs[FAST486_REG_ESP].Long = Offset;
}

VOID NTAPI Fast486ExecuteAt(PFAST486_STATE State, USHORT Segment, ULONG Offset)
{
    State->SegmentRegs[FAST486_REG_CS].Selector = Segment;
    State->InstPtr.Long = Offset;
}

/* The whole BIOS call is one step: it sees the registers, changes them all and returns behind the INT */
VOID NTAPI Fast486StepInto(PFAST486_STATE State)
{
    static const FAST486_GEN_REGS Order[] = { FAST486_REG_EAX, FAST486_REG_EBX, FAST486_REG_ECX, FAST486_REG_EDX,
                                              FAST486_REG_ESI, FAST486_REG_EDI, FAST486_REG_EBP };
    ULONG i;

    Steps++;
    for (i = 0; i < RTL_NUMBER_OF(Order); i++)
    {
        HOST_CHECK_MSG(State->GeneralRegs[Order[i]].Long == 0x10001 + i, "register %u reaches the BIOS as 0x%x", i,
                       (unsigned)State->GeneralRegs[Order[i]].Long);
        State->GeneralRegs[Order[i]].Long = 0x20001 + i;
    }
    HOST_CHECK(State->SegmentRegs[FAST486_REG_DS].Selector == 0x40);
    HOST_CHECK(State->SegmentRegs[FAST486_REG_ES].Selector == 0x9000);
    State->InstPtr.Long += 2;
}

int main(void)
{
    X86_BIOS_REGISTERS Registers = { .Eax = 0x10001, .Ebx = 0x10002, .Ecx = 0x10003, .Edx = 0x10004,
                                     .Esi = 0x10005, .Edi = 0x10006, .Ebp = 0x10007, .SegDs = 0x40, .SegEs = 0x9000 };

    HOST_CHECK_MSG(!x86BiosCall(0x10, &Registers), "a BIOS call before the BIOS memory is mapped fails");

    x86BiosMemoryMapping = Memory;
    x86BiosIsInitialized = TRUE;
    HOST_CHECK(x86BiosCall(0x10, &Registers));
    HOST_CHECK(Steps == 1);
    HOST_CHECK(Registers.Eax == 0x20001 && Registers.Ebx == 0x20002 && Registers.Ecx == 0x20003);
    HOST_CHECK(Registers.Edx == 0x20004 && Registers.Esi == 0x20005 && Registers.Edi == 0x20006);
    HOST_CHECK_MSG(Registers.Ebp == 0x20007, "Ebp comes back from the BIOS as 0x%x", (unsigned)Registers.Ebp);

    return HOST_CHECK_DONE();
}
