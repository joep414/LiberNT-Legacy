/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A video BIOS call goes to the HAL and leaves the low user memory of every process alone
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/drivers/videoprt/int10.c"
#include <hostrt.h>

PKPROCESS CsrProcess;
KMUTEX VideoPortInt10Mutex;

static KPROCESS Csrss;
static ULONG UserMemoryCalls, BiosCalls;
static LONG MutexDepth;
static BOOLEAN BiosFails;

NTSTATUS NTAPI ZwAllocateVirtualMemory(HANDLE ProcessHandle, PVOID *BaseAddress, ULONG_PTR ZeroBits,
                                       PSIZE_T RegionSize, ULONG AllocationType, ULONG Protect)
{
    /* What the memory manager says to an address below 64 KB */
    UserMemoryCalls++;
    return STATUS_CONFLICTING_ADDRESSES;
}

NTSTATUS NTAPI ZwFreeVirtualMemory(HANDLE ProcessHandle, PVOID *BaseAddress, PSIZE_T RegionSize, ULONG FreeType)
{
    UserMemoryCalls++;
    return STATUS_MEMORY_NOT_ALLOCATED;
}

NTSTATUS NTAPI ZwOpenSection(PHANDLE SectionHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes)
{
    UserMemoryCalls++;
    return STATUS_ACCESS_DENIED;
}

NTSTATUS NTAPI ZwMapViewOfSection(HANDLE SectionHandle, HANDLE ProcessHandle, PVOID *BaseAddress, ULONG_PTR ZeroBits,
                                  SIZE_T CommitSize, PLARGE_INTEGER SectionOffset, PSIZE_T ViewSize,
                                  SECTION_INHERIT InheritDisposition, ULONG AllocationType, ULONG Protect)
{
    UserMemoryCalls++;
    return STATUS_CONFLICTING_ADDRESSES;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle)
{
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable,
                                     PLARGE_INTEGER Timeout)
{
    HOST_CHECK(Object == &VideoPortInt10Mutex);
    MutexDepth++;
    return STATUS_SUCCESS;
}

LONG NTAPI KeReleaseMutex(PKMUTEX Mutex, BOOLEAN Wait)
{
    HOST_CHECK(Mutex == &VideoPortInt10Mutex);
    MutexDepth--;
    return 0;
}

BOOLEAN NTAPI x86BiosCall(ULONG InterruptNumber, PX86_BIOS_REGISTERS Registers)
{
    BiosCalls++;
    HOST_CHECK_MSG(InterruptNumber == 0x10, "the video interrupt is called, not 0x%x", InterruptNumber);
    HOST_CHECK_MSG(MutexDepth == 1, "BIOS calls are made one at a time");
    HOST_CHECK(Registers->Eax == 1 && Registers->Ebx == 2 && Registers->Ecx == 3 && Registers->Edx == 4);
    HOST_CHECK(Registers->Esi == 5 && Registers->Edi == 6 && Registers->Ebp == 7);
    HOST_CHECK(Registers->SegDs == 8 && Registers->SegEs == 9);
    if (BiosFails)
        return FALSE;

    Registers->Eax = 0x4F;
    Registers->Ebp = 0x77;
    Registers->SegEs = 0xC000;
    return TRUE;
}

NTSTATUS NTAPI x86BiosAllocateBuffer(ULONG *Size, USHORT *Segment, USHORT *Offset)
{
    if (*Size > PAGE_SIZE)
        return STATUS_INSUFFICIENT_RESOURCES;

    *Size = PAGE_SIZE;
    *Segment = 0x9000;
    *Offset = 0;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI x86BiosFreeBuffer(USHORT Segment, USHORT Offset)
{
    return Segment == 0x9000 && Offset == 0 ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
}

NTSTATUS NTAPI x86BiosReadMemory(USHORT Segment, USHORT Offset, PVOID Buffer, ULONG Size)
{
    RtlFillMemory(Buffer, Size, 0x5A);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI x86BiosWriteMemory(USHORT Segment, USHORT Offset, PVOID Buffer, ULONG Size)
{
    return STATUS_SUCCESS;
}

static VP_STATUS Call(PINT10_BIOS_ARGUMENTS Arguments)
{
    INT10_BIOS_ARGUMENTS Given = { .Eax = 1, .Ebx = 2, .Ecx = 3, .Edx = 4, .Esi = 5, .Edi = 6, .Ebp = 7,
                                   .SegDs = 8, .SegEs = 9 };

    *Arguments = Given;
    return IntInt10CallBios(NULL, Arguments);
}

int main(void)
{
    INT10_BIOS_ARGUMENTS Arguments;
    USHORT Segment = 0, Offset = 0;
    ULONG Length = 256;
    UCHAR Byte = 0;

    CsrProcess = &Csrss;

    HOST_CHECK_MSG(Call(&Arguments) == NO_ERROR, "a BIOS call succeeds");
    HOST_CHECK_MSG(BiosCalls == 1, "the HAL makes the BIOS call");
    HOST_CHECK_MSG(Arguments.Eax == 0x4F && Arguments.Ebp == 0x77 && Arguments.SegEs == 0xC000,
                   "the registers the BIOS set are returned");
    HOST_CHECK_MSG(UserMemoryCalls == 0, "a BIOS call changes user memory %u times", UserMemoryCalls);

    BiosFails = TRUE;
    HOST_CHECK_MSG(Call(&Arguments) == ERROR_INVALID_PARAMETER, "a failed BIOS call is reported");
    HOST_CHECK_MSG(MutexDepth == 0, "a failed BIOS call releases the mutex");

    HOST_CHECK(IntInt10AllocateBuffer(NULL, &Segment, &Offset, &Length) == NO_ERROR);
    HOST_CHECK_MSG(Segment == 0x9000 && Offset == 0 && Length == PAGE_SIZE, "the buffer is the HAL's");
    HOST_CHECK(IntInt10WriteMemory(NULL, Segment, Offset, &Byte, sizeof(Byte)) == NO_ERROR);
    HOST_CHECK(IntInt10ReadMemory(NULL, Segment, Offset, &Byte, sizeof(Byte)) == NO_ERROR && Byte == 0x5A);
    HOST_CHECK(IntInt10FreeBuffer(NULL, Segment, Offset) == NO_ERROR);
    HOST_CHECK(IntInt10FreeBuffer(NULL, Segment + 1, Offset) == ERROR_INVALID_PARAMETER);

    Length = PAGE_SIZE + 1;
    HOST_CHECK(IntInt10AllocateBuffer(NULL, &Segment, &Offset, &Length) == ERROR_NOT_ENOUGH_MEMORY);
    HOST_CHECK_MSG(UserMemoryCalls == 0, "the BIOS buffer changes user memory %u times", UserMemoryCalls);

    return HOST_CHECK_DONE();
}
