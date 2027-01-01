/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     VideoPortMapMemory and VideoPortUnmapMemory report failures and honor the process handle
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/drivers/videoprt/resource.c"
#include <hostrt.h>
#include <stdlib.h>

#define PROCESS ((HANDLE)0x44)
#define OTHER_PROCESS ((HANDLE)0x48)
#define USER_VIEW ((PVOID)0x700000)
#define SECTION ((HANDLE)0x60)

static UCHAR Kernel[4096];
static HANDLE ViewProcess;
static BOOLEAN FailUser, FailKernel, Wow64;
static ULONG_PTR ViewZeroBits;
static LONG References;
static UCHAR Target;
static POBJECT_TYPE ProcessType;
POBJECT_TYPE *PsProcessType = &ProcessType;
static ULONG Unmaps, KernelMaps, ViewProtect;
static VIDEO_PORT_DEVICE_EXTENSION *Device;

NTSTATUS NTAPI ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK Access, POBJECT_TYPE Type, KPROCESSOR_MODE Mode,
                                         PVOID *Object, POBJECT_HANDLE_INFORMATION Information)
{
    HOST_CHECK(Handle == PROCESS || Handle == NtCurrentProcess());
    HOST_CHECK(Type == ProcessType && Mode == KernelMode);
    References++;
    *Object = &Target;
    return STATUS_SUCCESS;
}

LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object)
{
    HOST_CHECK(Object == &Target && References > 0);
    return --References;
}

PVOID NTAPI PsGetProcessWow64Process(PEPROCESS Process)
{
    HOST_CHECK((PVOID)Process == &Target && References > 0);
    return Wow64 ? &Target : NULL;
}

BOOLEAN NTAPI HalTranslateBusAddress(INTERFACE_TYPE InterfaceType, ULONG BusNumber, PHYSICAL_ADDRESS BusAddress,
                                     PULONG AddressSpace, PPHYSICAL_ADDRESS TranslatedAddress)
{
    *TranslatedAddress = BusAddress;
    if (*AddressSpace)
        TranslatedAddress->QuadPart = 0x3C0;
    return TRUE;
}

PVOID NTAPI MmMapIoSpace(PHYSICAL_ADDRESS PhysicalAddress, SIZE_T NumberOfBytes, MEMORY_CACHING_TYPE CacheType)
{
    if (FailKernel)
        return NULL;
    KernelMaps++;
    return Kernel;
}

VOID NTAPI MmUnmapIoSpace(PVOID BaseAddress, SIZE_T NumberOfBytes)
{
    HOST_CHECK(BaseAddress == Kernel);
    HOST_CHECK(NumberOfBytes == sizeof(Kernel));
    HOST_CHECK(KernelMaps != 0);
    KernelMaps--;
}

NTSTATUS NTAPI ZwOpenSection(PHANDLE SectionHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes)
{
    *SectionHandle = SECTION;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle)
{
    HOST_CHECK(Handle == SECTION);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwMapViewOfSection(HANDLE SectionHandle, HANDLE ProcessHandle, PVOID *BaseAddress, ULONG_PTR ZeroBits,
                                  SIZE_T CommitSize, PLARGE_INTEGER SectionOffset, PSIZE_T ViewSize,
                                  SECTION_INHERIT InheritDisposition, ULONG AllocationType, ULONG Win32Protect)
{
    HOST_CHECK(SectionHandle == SECTION);
    if (FailUser)
        return STATUS_INVALID_PARAMETER;
    ViewProcess = ProcessHandle;
    ViewProtect = Win32Protect;
    ViewZeroBits = ZeroBits;
    *BaseAddress = USER_VIEW;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwUnmapViewOfSection(HANDLE ProcessHandle, PVOID BaseAddress)
{
    Unmaps++;
    if (BaseAddress != USER_VIEW || ViewProcess == NULL)
        return STATUS_NOT_MAPPED_VIEW;
    if (ProcessHandle != ViewProcess)
        return STATUS_INVALID_HANDLE;
    ViewProcess = NULL;
    return STATUS_SUCCESS;
}

static PVOID View;

static VP_STATUS Map(HANDLE Process, ULONG Space)
{
    PHYSICAL_ADDRESS Address;
    ULONG Length = sizeof(Kernel);

    Address.QuadPart = 0xE0000000;
    View = Process;
    return VideoPortMapMemory(Device->MiniPortDeviceExtension, Address, &Length, &Space, &View);
}

static VP_STATUS Unmap(PVOID Address, HANDLE Process)
{
    return VideoPortUnmapMemory(Device->MiniPortDeviceExtension, Address, Process);
}

int main(void)
{
    Device = calloc(1, sizeof(*Device) + 8);
    Device->AdapterInterfaceType = PCIBus;
    InitializeListHead(&Device->AddressMappingListHead);

    HOST_CHECK_MSG(Map(PROCESS, 0) == NO_ERROR && View == USER_VIEW && ViewProcess == PROCESS,
                   "a mapping in a process succeeds");
    HOST_CHECK_MSG(Unmap(View, PROCESS) == NO_ERROR && ViewProcess == NULL, "its handle releases it");
    HOST_CHECK_MSG(Map(NULL, VIDEO_MEMORY_SPACE_USER_MODE) == NO_ERROR && ViewProcess == NtCurrentProcess(),
                   "a mapping in the current process succeeds");
    HOST_CHECK_MSG(Unmap(View, NULL) == NO_ERROR && ViewProcess == NULL, "no handle releases it from the current process");
    HOST_CHECK_MSG(Unmap(USER_VIEW, NULL) == ERROR_INVALID_PARAMETER, "a view released twice is an invalid parameter");
    HOST_CHECK_MSG(Map(PROCESS, 0) == NO_ERROR && Unmap(View, OTHER_PROCESS) == ERROR_INVALID_PARAMETER &&
                   ViewProcess == PROCESS, "a view of another process is an invalid parameter");
    Unmap(USER_VIEW, PROCESS);

    HOST_CHECK_MSG(Map(PROCESS, 0) == NO_ERROR && ViewProtect == PAGE_READWRITE, "a mapping in a process is not write-combined unasked");
    Unmap(USER_VIEW, PROCESS);
    HOST_CHECK_MSG(Map(PROCESS, VIDEO_MEMORY_SPACE_P6CACHE) == NO_ERROR && ViewProtect == (PAGE_READWRITE | PAGE_WRITECOMBINE),
                   "a mapping in a process can be write-combined");
    Unmap(USER_VIEW, PROCESS);

    HOST_CHECK_MSG(ViewZeroBits == 0, "a mapping in a native process may be anywhere");
    Wow64 = TRUE;
    HOST_CHECK_MSG(Map(PROCESS, 0) == NO_ERROR && ViewZeroBits == 0x7fffffff && References == 0,
                   "a mapping in a 32-bit process is where it can reach it");
    Unmap(USER_VIEW, PROCESS);
    Wow64 = FALSE;

    FailUser = TRUE;
    HOST_CHECK_MSG(Map(PROCESS, 0) == ERROR_NOT_ENOUGH_MEMORY, "a failed mapping in a process is an error");
    HOST_CHECK_MSG(View == NULL && ViewProcess == NULL, "a failed mapping in a process returns no address");
    FailUser = FALSE;

    Unmaps = 0;
    HOST_CHECK_MSG(Map(NULL, 0) == NO_ERROR && View == Kernel && KernelMaps == 1, "a kernel mapping succeeds");
    HOST_CHECK_MSG(Map(NULL, 0) == NO_ERROR && View == Kernel && KernelMaps == 1, "the same range is mapped once");
    HOST_CHECK_MSG(Unmap(Kernel, NULL) == NO_ERROR && KernelMaps == 1, "the first release keeps it");
    HOST_CHECK_MSG(Unmap(Kernel, NULL) == NO_ERROR && KernelMaps == 0 && IsListEmpty(&Device->AddressMappingListHead),
                   "the last release unmaps it");
    HOST_CHECK_MSG(Unmaps == 0, "a kernel mapping is never released as a view");
    FailKernel = TRUE;
    HOST_CHECK_MSG(Map(NULL, 0) == ERROR_NOT_ENOUGH_MEMORY && View == NULL, "a failed kernel mapping is an error");
    FailKernel = FALSE;
    HostPoolFailAfter = 0;
    HOST_CHECK_MSG(Map(NULL, 0) == ERROR_NOT_ENOUGH_MEMORY && View == NULL,
                   "a kernel mapping that cannot be recorded is an error");
    HOST_CHECK_MSG(KernelMaps == 0, "a kernel mapping that cannot be recorded is not leaked");
    HostPoolFailAfter = -1;

    Unmaps = 0;
    HOST_CHECK_MSG(Map(NULL, VIDEO_MEMORY_SPACE_IO) == NO_ERROR && View == (PVOID)0x3C0 && KernelMaps == 0,
                   "ports need no mapping");
    HOST_CHECK_MSG(Unmap(View, NULL) == NO_ERROR && Unmaps == 0, "releasing ports succeeds and touches no view");
    HOST_CHECK_MSG(Unmap(NULL, NULL) == ERROR_INVALID_PARAMETER, "no address is an invalid parameter");

    KernelMaps = 0;
    Map(NULL, 0);
    VideoPortFreeDeviceBase(Device->MiniPortDeviceExtension, Kernel);
    HOST_CHECK_MSG(KernelMaps == 0, "VideoPortFreeDeviceBase releases a kernel mapping");

    free(Device);
    return HOST_CHECK_DONE();
}
