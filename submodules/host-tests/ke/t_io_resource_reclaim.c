/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A driver may report the resources its own device was assigned, and no other device may take them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/io/pnpmgr/pnpresdb.c"
#include "ntos/io/iomgr/iorsrc.c"
#include <hostrt.h>
#include "cm_decode.h"
#include "cm_next.h"

typedef struct _TEST_DEVICE
{
    DEVICE_NODE Node;
    DEVICE_OBJECT Pdo;
    EXTENDED_DEVOBJ_EXTENSION Extension;
} TEST_DEVICE;

static DRIVER_OBJECT Driver;
static TEST_DEVICE Display, Other;

/* No resource map in the registry: the database starts empty, and reports are kept in it alone */
NTSTATUS NTAPI ZwOpenKey(PHANDLE KeyHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes)
{
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

NTSTATUS NTAPI IopCreateRegistryKeyEx(PHANDLE Handle, HANDLE BaseHandle, PUNICODE_STRING KeyName, ACCESS_MASK DesiredAccess,
                                      ULONG CreateOptions, PULONG Disposition)
{
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

ULONG64 NTAPI MmGetPhysicalAddressLimit(VOID)
{
    return 1ULL << 36;
}

PDEVICE_NODE FASTCALL IopGetDeviceNode(PDEVICE_OBJECT DeviceObject)
{
    return ((PEXTENDED_DEVOBJ_EXTENSION)DeviceObject->DeviceObjectExtension)->DeviceNode;
}

/* The resource assignment lock is a mutex, which its owner may take again */
static LONG LockDepth;

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable,
                                     PLARGE_INTEGER Timeout)
{
    HOST_CHECK(Object == &IopResourceAssignmentLock);
    IopResourceAssignmentLock.OwnerThread = KeGetCurrentThread();
    LockDepth++;
    return STATUS_SUCCESS;
}

LONG NTAPI KeReleaseMutex(PRKMUTEX Mutex, BOOLEAN Wait)
{
    HOST_CHECK(Mutex == &IopResourceAssignmentLock && LockDepth > 0);
    if (--LockDepth == 0)
        Mutex->OwnerThread = NULL;
    return 0;
}

static VOID InitDevice(TEST_DEVICE *Device)
{
    Device->Extension.DeviceNode = &Device->Node;
    Device->Pdo.DeviceObjectExtension = (PDEVOBJ_EXTENSION)&Device->Extension;
    Device->Node.PhysicalDeviceObject = &Device->Pdo;
}

static CM_RESOURCE_LIST MemoryList(ULONG Start, ULONG Length)
{
    CM_RESOURCE_LIST List = { .Count = 1 };
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Desc = &List.List[0].PartialResourceList.PartialDescriptors[0];

    List.List[0].PartialResourceList.Count = 1;
    Desc->Type = CmResourceTypeMemory;
    Desc->ShareDisposition = CmResourceShareDeviceExclusive;
    Desc->u.Memory.Start.QuadPart = Start;
    Desc->u.Memory.Length = Length;
    return List;
}

static BOOLEAN Conflicts(TEST_DEVICE *Device, ULONG Start, ULONG Length)
{
    CM_RESOURCE_LIST List = MemoryList(Start, Length);
    BOOLEAN Conflict = 0xCC;

    IoReportResourceForDetection(&Driver, NULL, 0, Device ? &Device->Pdo : NULL, &List, sizeof(List), &Conflict);
    HOST_CHECK_MSG(Conflict == TRUE || Conflict == FALSE, "the conflict state was not set");
    return Conflict;
}

int main(void)
{
    CM_RESOURCE_LIST Assigned = MemoryList(0xFC000000, 0x2000000);

    InitDevice(&Display);
    InitDevice(&Other);
    IopResDbInitialize();
    IopResDbEnsureSeeded();
    KeWaitForSingleObject(&IopResourceAssignmentLock, Executive, KernelMode, FALSE, NULL);
    IopResDbReserve(&Display.Node, &Assigned, NULL);
    KeReleaseMutex(&IopResourceAssignmentLock, FALSE);

    HOST_CHECK_MSG(Conflicts(&Other, 0xFC000000, 0x1000), "another device may take an assigned range");
    HOST_CHECK_MSG(!Conflicts(&Display, 0xFC000000, 0x2000000), "a device conflicts with its own assigned range");
    HOST_CHECK_MSG(!Conflicts(&Display, 0xFC000000, 0x2000000), "a device conflicts with its own earlier report");
    HOST_CHECK_MSG(Conflicts(&Other, 0xFD000000, 0x1000), "another device may take a range that was assigned and reported");
    HOST_CHECK_MSG(!Conflicts(&Other, 0xE0000000, 0x1000), "a free range conflicts");
    HOST_CHECK_MSG(Conflicts(&Display, 0xE0000000, 0x1000), "a device may take a range another device reported");
    HOST_CHECK_MSG(LockDepth == 0, "the resource assignment lock is left held");
    return HOST_CHECK_DONE();
}
