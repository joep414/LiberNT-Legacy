/*
 * PROJECT:     LiberNT shell
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Drive letter broadcasts and shell notifications for the volumes of the session
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "shelldesktop.h"
#include <dbt.h>
#include <winioctl.h>
#include <ntddstor.h>
#include <cfgmgr32.h>

#define VOLUME_RECHECK_DELAY 250
#define VOLUME_RECHECKS 40

static const GUID DesktopVolumeInterface = { 0x53f5630d, 0xb6bf, 0x11d0, { 0x94, 0xf2, 0x00, 0xa0, 0xc9, 0x1e, 0xfb, 0x8b } };
static const GUID DesktopCdRomInterface = { 0x53f56308, 0xb6bf, 0x11d0, { 0x94, 0xf2, 0x00, 0xa0, 0xc9, 0x1e, 0xfb, 0x8b } };
static const GUID DesktopMediaArrival = { 0xd07433c0, 0xa98e, 0x11d2, { 0x91, 0x7a, 0x00, 0xa0, 0xc9, 0x06, 0x8f, 0xf3 } };
static const GUID DesktopMediaRemoval = { 0xd07433c1, 0xa98e, 0x11d2, { 0x91, 0x7a, 0x00, 0xa0, 0xc9, 0x06, 0x8f, 0xf3 } };

struct _DESKTOP_VOLUMES
{
    HWND Window;
    HDEVNOTIFY Notify;
    HDEVNOTIFY Media[26];
    HANDLE Changed;
    HANDLE Stop;
    HANDLE Thread;
    LONG Pending;
    LONG MediaInserted;
    LONG MediaRemoved;
    WCHAR Targets[26][MAX_PATH];
};

static
BOOL
DesktopVolumeTarget(
    _In_ ULONG Drive,
    _Out_writes_(MAX_PATH) PWSTR Target)
{
    WCHAR Name[] = L"A:";
    PCWSTR Rest;

    Name[0] = (WCHAR)(L'A' + Drive);
    Target[0] = UNICODE_NULL;
    if (!QueryDosDeviceW(Name, Target, MAX_PATH))
    {
        Target[0] = UNICODE_NULL;
        return FALSE;
    }
    if (_wcsnicmp(Target, L"\\Device\\", 8))
    {
        Target[0] = UNICODE_NULL;
        return FALSE;
    }
    Rest = Target + 8;
    if (!*Rest || wcschr(Rest, L'\\'))
    {
        Target[0] = UNICODE_NULL;
        return FALSE;
    }
    return TRUE;
}

static
VOID
DesktopVolumeBroadcast(
    _In_ WPARAM Event,
    _In_ DWORD Letters,
    _In_ WORD Flags)
{
    DEV_BROADCAST_VOLUME Volume;
    DWORD Recipients = BSM_APPLICATIONS;

    if (!Letters)
        return;
    ZeroMemory(&Volume, sizeof(Volume));
    Volume.dbcv_size = sizeof(Volume);
    Volume.dbcv_devicetype = DBT_DEVTYP_VOLUME;
    Volume.dbcv_unitmask = Letters;
    Volume.dbcv_flags = Flags;
    BroadcastSystemMessageExW(BSF_NOHANG | BSF_NOTIMEOUTIFNOTHUNG | BSF_FORCEIFHUNG, &Recipients, WM_DEVICECHANGE, Event,
                              (LPARAM)&Volume, NULL);
}

/* Opening a drive without access to its data neither mounts nor locks the disc */
static
HANDLE
DesktopVolumeOpenDevice(
    _In_ PCWSTR Path,
    _Out_ PSTORAGE_DEVICE_NUMBER Number)
{
    HANDLE Device = CreateFileW(Path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    DWORD Size;

    if (Device == INVALID_HANDLE_VALUE)
        return NULL;
    if (!DeviceIoControl(Device, IOCTL_STORAGE_GET_DEVICE_NUMBER, NULL, 0, Number, sizeof(*Number), &Size, NULL))
    {
        CloseHandle(Device);
        return NULL;
    }
    return Device;
}

/* Disc events name the physical device. The device interface opens that device; the drive letter opens the one above it. */
static
HDEVNOTIFY
DesktopVolumeWatchDrive(
    _In_ HWND Window,
    _In_ ULONG Drive)
{
    WCHAR Name[] = L"\\\\.\\A:";
    STORAGE_DEVICE_NUMBER Wanted, Number;
    HDEVNOTIFY Notify = NULL;
    PWSTR List, Path;
    HANDLE Device;
    ULONG Length;

    Name[4] = (WCHAR)(L'A' + Drive);
    Device = DesktopVolumeOpenDevice(Name, &Wanted);
    if (!Device)
        return NULL;
    CloseHandle(Device);

    if (CM_Get_Device_Interface_List_SizeW(&Length, (LPGUID)&DesktopCdRomInterface, NULL,
                                           CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS || !Length)
    {
        return NULL;
    }
    List = (PWSTR)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Length * sizeof(WCHAR));
    if (!List)
        return NULL;
    if (CM_Get_Device_Interface_ListW((LPGUID)&DesktopCdRomInterface, NULL, List, Length,
                                      CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS)
    {
        List[0] = UNICODE_NULL;
    }
    for (Path = List; *Path && !Notify; Path += wcslen(Path) + 1)
    {
        Device = DesktopVolumeOpenDevice(Path, &Number);
        if (!Device)
            continue;
        if (Number.DeviceType == Wanted.DeviceType && Number.DeviceNumber == Wanted.DeviceNumber)
        {
            DEV_BROADCAST_HANDLE Filter;

            ZeroMemory(&Filter, sizeof(Filter));
            Filter.dbch_size = sizeof(Filter);
            Filter.dbch_devicetype = DBT_DEVTYP_HANDLE;
            Filter.dbch_handle = Device;
            Notify = RegisterDeviceNotificationW(Window, &Filter, DEVICE_NOTIFY_WINDOW_HANDLE);
        }
        /* The registration outlives the handle, which would keep the drive from being removed */
        CloseHandle(Device);
    }
    HeapFree(GetProcessHeap(), 0, List);
    return Notify;
}

static
VOID
DesktopVolumeForgetMedia(
    _Inout_ PDESKTOP_VOLUMES Volumes,
    _In_ ULONG Drive)
{
    HDEVNOTIFY Notify = (HDEVNOTIFY)InterlockedExchangePointer((PVOID *)&Volumes->Media[Drive], NULL);

    if (Notify)
        UnregisterDeviceNotification(Notify);
}

static
VOID
DesktopVolumesWatchMedia(
    _Inout_ PDESKTOP_VOLUMES Volumes)
{
    WCHAR Root[] = L"A:\\";
    ULONG Drive;

    for (Drive = 0; Drive < 26; Drive++)
    {
        Root[0] = (WCHAR)(L'A' + Drive);
        if (!Volumes->Media[Drive] && Volumes->Targets[Drive][0] && GetDriveTypeW(Root) == DRIVE_CDROM)
            InterlockedExchangePointer((PVOID *)&Volumes->Media[Drive], DesktopVolumeWatchDrive(Volumes->Window, Drive));
    }
}

/* A disc that was exchanged is first announced as removed */
static
VOID
DesktopVolumeAnnounceMedia(
    _Inout_ PDESKTOP_VOLUMES Volumes)
{
    DesktopVolumeBroadcast(DBT_DEVICEREMOVECOMPLETE, (DWORD)InterlockedExchange(&Volumes->MediaRemoved, 0), DBTF_MEDIA);
    DesktopVolumeBroadcast(DBT_DEVICEARRIVAL, (DWORD)InterlockedExchange(&Volumes->MediaInserted, 0), DBTF_MEDIA);
}

static
VOID
DesktopVolumeScan(
    _Inout_ PDESKTOP_VOLUMES Volumes,
    _In_ BOOL Announce)
{
    WCHAR Target[MAX_PATH];
    DWORD Added = 0, Removed = 0, Present = GetLogicalDrives();
    ULONG Drive;

    for (Drive = 0; Drive < 26; Drive++)
    {
        if (!(Present & (1UL << Drive)) || !DesktopVolumeTarget(Drive, Target))
            Target[0] = UNICODE_NULL;
        if (!_wcsicmp(Target, Volumes->Targets[Drive]))
            continue;
        if (Volumes->Targets[Drive][0])
            Removed |= 1UL << Drive;
        if (Target[0])
            Added |= 1UL << Drive;
        DesktopVolumeForgetMedia(Volumes, Drive);
        StringCchCopyW(Volumes->Targets[Drive], MAX_PATH, Target);
    }
    if (!Announce)
        return;
    DesktopVolumeBroadcast(DBT_DEVICEREMOVECOMPLETE, Removed, 0);
    DesktopVolumeBroadcast(DBT_DEVICEARRIVAL, Added, 0);
}

static
DWORD
WINAPI
DesktopVolumeThread(
    _In_ LPVOID Parameter)
{
    PDESKTOP_VOLUMES Volumes = (PDESKTOP_VOLUMES)Parameter;
    HANDLE Waits[2] = { Volumes->Stop, Volumes->Changed };
    ULONG Rechecks = 0;

    for (;;)
    {
        DesktopVolumesWatchMedia(Volumes);

        DWORD Wait = WaitForMultipleObjects(2, Waits, FALSE, Rechecks ? VOLUME_RECHECK_DELAY : INFINITE);

        if (Wait == WAIT_OBJECT_0)
            break;
        if (Wait == WAIT_OBJECT_0 + 1)
        {
            if (InterlockedExchange(&Volumes->Pending, 0))
                Rechecks = VOLUME_RECHECKS;
        }
        else if (Wait == WAIT_TIMEOUT)
        {
            Rechecks--;
        }
        else
        {
            break;
        }
        DesktopVolumeScan(Volumes, TRUE);
        DesktopVolumeAnnounceMedia(Volumes);
    }
    return 0;
}

PDESKTOP_VOLUMES
DesktopVolumesStart(
    _In_ HWND Window)
{
    DEV_BROADCAST_DEVICEINTERFACE_W Filter;
    PDESKTOP_VOLUMES Volumes;

    Volumes = (PDESKTOP_VOLUMES)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Volumes));
    if (!Volumes)
        return NULL;
    Volumes->Window = Window;
    Volumes->Changed = CreateEventW(NULL, FALSE, FALSE, NULL);
    Volumes->Stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!Volumes->Changed || !Volumes->Stop)
    {
        DesktopVolumesStop(Volumes);
        return NULL;
    }
    DesktopVolumeScan(Volumes, FALSE);
    Volumes->Thread = CreateThread(NULL, 0, DesktopVolumeThread, Volumes, 0, NULL);
    if (!Volumes->Thread)
    {
        DesktopVolumesStop(Volumes);
        return NULL;
    }
    ZeroMemory(&Filter, sizeof(Filter));
    Filter.dbcc_size = sizeof(Filter);
    Filter.dbcc_devicetype = DBT_DEVTYP_DEVICEINTERFACE;
    Filter.dbcc_classguid = DesktopVolumeInterface;
    Volumes->Notify = RegisterDeviceNotificationW(Window, &Filter, DEVICE_NOTIFY_WINDOW_HANDLE);
    return Volumes;
}

VOID
DesktopVolumesStop(
    _In_opt_ PDESKTOP_VOLUMES Volumes)
{
    ULONG Drive;

    if (!Volumes)
        return;
    if (Volumes->Notify)
        UnregisterDeviceNotification(Volumes->Notify);
    if (Volumes->Thread)
    {
        MSG Message;

        SetEvent(Volumes->Stop);
        while (MsgWaitForMultipleObjects(1, &Volumes->Thread, FALSE, INFINITE, QS_SENDMESSAGE) == WAIT_OBJECT_0 + 1)
            PeekMessageW(&Message, NULL, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE);
        CloseHandle(Volumes->Thread);
    }
    for (Drive = 0; Drive < 26; Drive++)
        DesktopVolumeForgetMedia(Volumes, Drive);
    if (Volumes->Stop)
        CloseHandle(Volumes->Stop);
    if (Volumes->Changed)
        CloseHandle(Volumes->Changed);
    HeapFree(GetProcessHeap(), 0, Volumes);
}

BOOL
DesktopVolumeInterfaceChange(
    _In_opt_ PDESKTOP_VOLUMES Volumes,
    _In_ WPARAM Event,
    _In_ const DEV_BROADCAST_HDR *Header)
{
    if (!Volumes || !Header || Header->dbch_devicetype != DBT_DEVTYP_DEVICEINTERFACE ||
        !IsEqualGUID(((const DEV_BROADCAST_DEVICEINTERFACE_W *)Header)->dbcc_classguid, DesktopVolumeInterface))
    {
        return FALSE;
    }
    UNREFERENCED_PARAMETER(Event);
    InterlockedExchange(&Volumes->Pending, 1);
    SetEvent(Volumes->Changed);
    return TRUE;
}

BOOL
DesktopVolumeMediaChange(
    _In_opt_ PDESKTOP_VOLUMES Volumes,
    _In_ WPARAM Event,
    _In_ const DEV_BROADCAST_HDR *Header)
{
    const DEV_BROADCAST_HANDLE *Handle = (const DEV_BROADCAST_HANDLE *)Header;
    ULONG Drive;

    if (!Volumes || !Header || Event != DBT_CUSTOMEVENT || Header->dbch_devicetype != DBT_DEVTYP_HANDLE || !Handle->dbch_hdevnotify)
        return FALSE;
    for (Drive = 0; Drive < 26 && Volumes->Media[Drive] != Handle->dbch_hdevnotify; Drive++);
    if (Drive == 26)
        return FALSE;

    if (IsEqualGUID(Handle->dbch_eventguid, DesktopMediaArrival))
    {
        InterlockedOr(&Volumes->MediaInserted, 1L << Drive);
    }
    else if (IsEqualGUID(Handle->dbch_eventguid, DesktopMediaRemoval))
    {
        InterlockedAnd(&Volumes->MediaInserted, ~(1L << Drive));
        InterlockedOr(&Volumes->MediaRemoved, 1L << Drive);
    }
    else
    {
        return TRUE;
    }
    SetEvent(Volumes->Changed);
    return TRUE;
}

LRESULT
DesktopVolumeChange(
    _In_ WPARAM Event,
    _In_ const DEV_BROADCAST_VOLUME *Volume,
    _Inout_ PDWORD KnownDrives)
{
    WCHAR Root[] = L"A:\\";
    ULONG Drive;

    if (Event != DBT_DEVICEARRIVAL && Event != DBT_DEVICEREMOVECOMPLETE)
        return 0;

    for (Drive = 0; Drive < 26; Drive++)
    {
        DWORD Bit = 1UL << Drive;

        if (!(Volume->dbcv_unitmask & Bit))
            continue;
        Root[0] = (WCHAR)(L'A' + Drive);
        if (Volume->dbcv_flags & DBTF_MEDIA)
        {
            SHChangeNotify((Event == DBT_DEVICEARRIVAL) ? SHCNE_MEDIAINSERTED : SHCNE_MEDIAREMOVED, SHCNF_PATHW, Root, NULL);
        }
        else if (Event == DBT_DEVICEARRIVAL)
        {
            SHChangeNotify(SHCNE_DRIVEADD, SHCNF_PATHW, Root, NULL);
            *KnownDrives |= Bit;
        }
        else
        {
            SHChangeNotify(SHCNE_DRIVEREMOVED, SHCNF_PATHW, Root, NULL);
            *KnownDrives &= ~Bit;
        }
    }
    return 0;
}
