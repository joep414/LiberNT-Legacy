/*
 * PROJECT:     LiberNT DirectX Graphics Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Retires the software fallback adapters while an XDDM display exists
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#include "dxgkrnl_private.h"
#include "xddm_core.h"
#include <wdmguid.h>
#include <ntddvdeo.h>

typedef struct _DXGKP_XDDM_INTERFACE
{
    LIST_ENTRY ListEntry;
    UNICODE_STRING SymbolicLinkName;
} DXGKP_XDDM_INTERFACE, *PDXGKP_XDDM_INTERFACE;

#define TAG_DXGK_XDDM 'dXxD'

static LIST_ENTRY g_XddmInterfaces;
static ULONG g_XddmInterfaceCount;
static PVOID g_XddmNotificationEntry;

static PDXGKP_XDDM_INTERFACE
DxgkpFindXddmInterface(
    _In_ PCUNICODE_STRING SymbolicLinkName)
{
    PLIST_ENTRY Entry;

    PAGED_CODE();

    for (Entry = g_XddmInterfaces.Flink; Entry != &g_XddmInterfaces; Entry = Entry->Flink)
    {
        PDXGKP_XDDM_INTERFACE Interface = CONTAINING_RECORD(Entry, DXGKP_XDDM_INTERFACE, ListEntry);

        if (RtlEqualUnicodeString(&Interface->SymbolicLinkName, SymbolicLinkName, TRUE))
            return Interface;
    }
    return NULL;
}

static VOID
DxgkpXddmInterfaceArrived(
    _In_ PCUNICODE_STRING SymbolicLinkName)
{
    PDXGKP_XDDM_INTERFACE Interface;
    ULONG PreviousCount;

    PAGED_CODE();

    if (DxgkIsAdapterDisplayInterface(SymbolicLinkName))
        return;

    DxgkAcquirePostDisplayOwnershipLock();
    if (DxgkpFindXddmInterface(SymbolicLinkName) != NULL)
    {
        DxgkReleasePostDisplayOwnershipLock();
        return;
    }

    Interface = ExAllocatePoolZero(PagedPool, sizeof(*Interface) + SymbolicLinkName->Length, TAG_DXGK_XDDM);
    if (Interface == NULL)
    {
        DxgkReleasePostDisplayOwnershipLock();
        DXGKRNL_ERR("XDDM_DISPLAY: no memory to track %wZ\n", SymbolicLinkName);
        return;
    }
    Interface->SymbolicLinkName.Buffer = (PWCH)(Interface + 1);
    Interface->SymbolicLinkName.MaximumLength = SymbolicLinkName->Length;
    RtlCopyUnicodeString(&Interface->SymbolicLinkName, SymbolicLinkName);
    ASSERT(Interface->SymbolicLinkName.Length == SymbolicLinkName->Length);
    InsertTailList(&g_XddmInterfaces, &Interface->ListEntry);

    PreviousCount = g_XddmInterfaceCount++;
    DXGKRNL_INFO("XDDM_DISPLAY: display adapter %wZ has no WDDM driver\n", SymbolicLinkName);
    if (DxgkXddmPresenceChanged(PreviousCount, g_XddmInterfaceCount))
        DxgkSetXddmDisplayPresent(TRUE);
    DxgkReleasePostDisplayOwnershipLock();
}

static VOID
DxgkpXddmInterfaceRemoved(
    _In_ PCUNICODE_STRING SymbolicLinkName)
{
    PDXGKP_XDDM_INTERFACE Interface;
    ULONG PreviousCount;

    PAGED_CODE();

    DxgkAcquirePostDisplayOwnershipLock();
    Interface = DxgkpFindXddmInterface(SymbolicLinkName);
    if (Interface == NULL)
    {
        DxgkReleasePostDisplayOwnershipLock();
        return;
    }
    RemoveEntryList(&Interface->ListEntry);
    ExFreePoolWithTag(Interface, TAG_DXGK_XDDM);

    ASSERT(g_XddmInterfaceCount != 0);
    PreviousCount = g_XddmInterfaceCount--;
    DXGKRNL_INFO("XDDM_DISPLAY: display adapter %wZ is gone\n", SymbolicLinkName);
    if (DxgkXddmPresenceChanged(PreviousCount, g_XddmInterfaceCount))
        DxgkSetXddmDisplayPresent(FALSE);
    DxgkReleasePostDisplayOwnershipLock();
}

static
NTSTATUS
NTAPI
DxgkpXddmInterfaceChange(
    _In_ PVOID NotificationStructure,
    _Inout_opt_ PVOID Context)
{
    PDEVICE_INTERFACE_CHANGE_NOTIFICATION Notification = NotificationStructure;

    PAGED_CODE();
    UNREFERENCED_PARAMETER(Context);
    ASSERT(Notification != NULL);
    ASSERT(Notification->SymbolicLinkName != NULL);

    if (IsEqualGUID(&Notification->Event, &GUID_DEVICE_INTERFACE_ARRIVAL))
        DxgkpXddmInterfaceArrived(Notification->SymbolicLinkName);
    else if (IsEqualGUID(&Notification->Event, &GUID_DEVICE_INTERFACE_REMOVAL))
        DxgkpXddmInterfaceRemoved(Notification->SymbolicLinkName);
    return STATUS_SUCCESS;
}

NTSTATUS
DxgkXddmInitialize(
    _In_ PDRIVER_OBJECT DriverObject)
{
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(g_XddmNotificationEntry == NULL);

    InitializeListHead(&g_XddmInterfaces);
    g_XddmInterfaceCount = 0;

    Status = IoRegisterPlugPlayNotification(EventCategoryDeviceInterfaceChange,
                                            PNPNOTIFY_DEVICE_INTERFACE_INCLUDE_EXISTING_INTERFACES,
                                            (PVOID)&GUID_DEVINTERFACE_DISPLAY_ADAPTER,
                                            DriverObject,
                                            DxgkpXddmInterfaceChange,
                                            NULL,
                                            &g_XddmNotificationEntry);
    if (!NT_SUCCESS(Status))
    {
        g_XddmNotificationEntry = NULL;
        DXGKRNL_ERR("XDDM_DISPLAY: display adapter arrivals not subscribed 0x%08lX\n", Status);
    }
    return Status;
}
