/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the shell announces when a disc is inserted into, removed from or exchanged in a drive
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <string.h>
#include <wctype.h>
#include <vector>
#include <hostcheck.h>
#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winuser.h>
#include <shlobj.h>
#include <dbt.h>
#include <winioctl.h>
#include <ntddstor.h>
#include <cfgmgr32.h>

#define WINDOW ((HWND)2)
#define LETTER(Drive) (1UL << ((Drive) - 'A'))

struct ANNOUNCED
{
    WPARAM Event;
    DWORD Letters;
    WORD Flags;
};

struct NOTIFIED
{
    LONG Event;
    WCHAR Drive;
};

static std::vector<ANNOUNCED> Announced;
static std::vector<NOTIFIED> Notified;
static std::vector<ULONG_PTR> Watched;      /* the devices with a registration */
static int OpenHandles, Signals;
static DWORD DrivesPresent;
static BOOL NoInterfaces;

typedef struct _DESKTOP_VOLUMES *PDESKTOP_VOLUMES;

/* D: is \Device\CdRom1 and E: is \Device\CdRom0, C: is a disk; the interfaces list the CD drives in their own order */
#define DISK_HANDLE 0x100
#define CDROM_HANDLE 0x200
#define INTERFACE_HANDLE 0x300

static HANDLE WINAPI TestCreateFile(PCWSTR Path, DWORD Access, DWORD Share, LPSECURITY_ATTRIBUTES, DWORD Disposition, DWORD, HANDLE)
{
    ULONG_PTR Handle = 0;

    HOST_CHECK(Access == 0);        /* read access would mount the disc */
    HOST_CHECK((Share & (FILE_SHARE_READ | FILE_SHARE_WRITE)) == (FILE_SHARE_READ | FILE_SHARE_WRITE));
    HOST_CHECK(Disposition == OPEN_EXISTING);
    if (!wcscmp(Path, L"\\\\.\\C:")) Handle = DISK_HANDLE;
    else if (!wcscmp(Path, L"\\\\.\\D:")) Handle = CDROM_HANDLE + 1;
    else if (!wcscmp(Path, L"\\\\.\\E:")) Handle = CDROM_HANDLE;
    else if (!wcscmp(Path, L"\\\\?\\first")) Handle = INTERFACE_HANDLE;
    else if (!wcscmp(Path, L"\\\\?\\second")) Handle = INTERFACE_HANDLE + 1;
    if (!Handle) return INVALID_HANDLE_VALUE;
    OpenHandles++;
    return (HANDLE)Handle;
}

static BOOL WINAPI TestDeviceIoControl(HANDLE Device, DWORD Code, LPVOID, DWORD, LPVOID Output, DWORD Size, LPDWORD Returned, LPOVERLAPPED)
{
    PSTORAGE_DEVICE_NUMBER Number = (PSTORAGE_DEVICE_NUMBER)Output;

    HOST_CHECK(Code == IOCTL_STORAGE_GET_DEVICE_NUMBER && Size == sizeof(*Number));
    Number->DeviceType = ((ULONG_PTR)Device & 0xf00) == DISK_HANDLE ? FILE_DEVICE_DISK : FILE_DEVICE_CD_ROM;
    Number->DeviceNumber = (ULONG_PTR)Device & 0xff;
    Number->PartitionNumber = (DWORD)-1;
    *Returned = sizeof(*Number);
    return TRUE;
}

static BOOL WINAPI TestCloseHandle(HANDLE) { OpenHandles--; return TRUE; }
static BOOL WINAPI TestSetEvent(HANDLE) { Signals++; return TRUE; }
static const WCHAR Interfaces[] = L"\\\\?\\gone\0\\\\?\\first\0\\\\?\\second\0";

static CONFIGRET WINAPI TestListSize(PULONG Length, LPGUID, DEVINSTID_W, ULONG)
{
    *Length = NoInterfaces ? 1 : _countof(Interfaces);
    return CR_SUCCESS;
}

static CONFIGRET WINAPI TestList(LPGUID, DEVINSTID_W, PWCHAR Buffer, ULONG Length, ULONG)
{
    if (NoInterfaces) Buffer[0] = 0;
    else memcpy(Buffer, Interfaces, Length * sizeof(WCHAR));
    return CR_SUCCESS;
}

static HDEVNOTIFY WINAPI TestRegister(HANDLE Recipient, LPVOID Filter, DWORD Flags)
{
    PDEV_BROADCAST_HANDLE Handle = (PDEV_BROADCAST_HANDLE)Filter;

    HOST_CHECK(Recipient == (HANDLE)WINDOW && Flags == DEVICE_NOTIFY_WINDOW_HANDLE);
    HOST_CHECK(Handle->dbch_size == sizeof(*Handle) && Handle->dbch_devicetype == DBT_DEVTYP_HANDLE);
    HOST_CHECK(((ULONG_PTR)Handle->dbch_handle & 0xf00) == INTERFACE_HANDLE);
    Watched.push_back((ULONG_PTR)Handle->dbch_handle);
    return (HDEVNOTIFY)((ULONG_PTR)Handle->dbch_handle + 0x1000);
}

static BOOL WINAPI TestUnregister(HDEVNOTIFY Notify)
{
    for (size_t i = 0; i < Watched.size(); i++)
    {
        if (Watched[i] + 0x1000 != (ULONG_PTR)Notify) continue;
        Watched.erase(Watched.begin() + i);
        return TRUE;
    }
    HOST_CHECK(!"an unknown registration was dropped");
    return FALSE;
}

static DWORD WINAPI TestDrives(void) { return DrivesPresent; }
static UINT WINAPI TestDriveType(PCWSTR Root) { return Root[0] == 'C' ? DRIVE_FIXED : DRIVE_CDROM; }

static DWORD WINAPI TestQueryDosDevice(PCWSTR Name, PWSTR Target, DWORD)
{
    wcscpy(Target, Name[0] == 'C' ? L"\\Device\\HarddiskVolume1" : Name[0] == 'D' ? L"\\Device\\CdRom1" : L"\\Device\\CdRom0");
    return 1;
}

static long WINAPI TestBroadcast(DWORD, LPDWORD, UINT Message, WPARAM Event, LPARAM Data, PBSMINFO)
{
    PDEV_BROADCAST_VOLUME Volume = (PDEV_BROADCAST_VOLUME)Data;

    HOST_CHECK(Message == WM_DEVICECHANGE && Volume->dbcv_devicetype == DBT_DEVTYP_VOLUME);
    Announced.push_back({ Event, Volume->dbcv_unitmask, Volume->dbcv_flags });
    return 1;
}

static void WINAPI TestChangeNotify(LONG Event, UINT, LPCVOID Item, LPCVOID) { Notified.push_back({ Event, ((PCWSTR)Item)[0] }); }
static HRESULT TestCopy(PWSTR Target, size_t, PCWSTR Source) { wcscpy(Target, Source); return S_OK; }
static LPVOID WINAPI TestAlloc(HANDLE, DWORD, SIZE_T Size) { return calloc(1, Size); }
static BOOL WINAPI TestFree(HANDLE, DWORD, LPVOID Data) { free(Data); return TRUE; }

#define CreateFileW TestCreateFile
#define DeviceIoControl TestDeviceIoControl
#define CloseHandle TestCloseHandle
#define SetEvent TestSetEvent
#define CM_Get_Device_Interface_List_SizeW TestListSize
#define CM_Get_Device_Interface_ListW TestList
#define RegisterDeviceNotificationW TestRegister
#define UnregisterDeviceNotification TestUnregister
#define GetLogicalDrives TestDrives
#define GetDriveTypeW TestDriveType
#define QueryDosDeviceW TestQueryDosDevice
#define BroadcastSystemMessageExW TestBroadcast
#define SHChangeNotify TestChangeNotify
#define StringCchCopyW TestCopy
#define GetProcessHeap() ((HANDLE)1)
#define HeapAlloc TestAlloc
#define HeapFree TestFree

#include "volume_types.h"
#include "volume_media.h"

static const GUID OtherEvent = { 0x9a8c3d68, 0xd0cb, 0x11d1, { 0x8f, 0xef, 0x00, 0xa0, 0xc9, 0xa0, 0x6d, 0x32 } };

static BOOL Send(PDESKTOP_VOLUMES Volumes, HDEVNOTIFY Notify, const GUID &Event)
{
    DEV_BROADCAST_HANDLE Handle = { sizeof(Handle), DBT_DEVTYP_HANDLE };

    Handle.dbch_hdevnotify = Notify;
    Handle.dbch_eventguid = Event;
    return DesktopVolumeMediaChange(Volumes, DBT_CUSTOMEVENT, (PDEV_BROADCAST_HDR)&Handle);
}

static void CheckAnnounced(PDESKTOP_VOLUMES Volumes, std::vector<ANNOUNCED> Expected)
{
    Announced.clear();
    DesktopVolumeAnnounceMedia(Volumes);
    HOST_CHECK(Announced.size() == Expected.size());
    for (size_t i = 0; i < Announced.size() && i < Expected.size(); i++)
    {
        HOST_CHECK(Announced[i].Event == Expected[i].Event);
        HOST_CHECK(Announced[i].Letters == Expected[i].Letters);
        HOST_CHECK(Announced[i].Flags == DBTF_MEDIA);
    }
}

/* A disc leaves its drive in place; the views must not see the drive come or go */
static void TestShellEvents(void)
{
    static const struct { WPARAM Event; WORD Flags; LONG Expected; DWORD Known; } Cases[] =
    {
        { DBT_DEVICEARRIVAL, DBTF_MEDIA, SHCNE_MEDIAINSERTED, LETTER('C') | LETTER('D') },
        { DBT_DEVICEREMOVECOMPLETE, DBTF_MEDIA, SHCNE_MEDIAREMOVED, LETTER('C') | LETTER('D') },
        { DBT_DEVICEREMOVECOMPLETE, 0, SHCNE_DRIVEREMOVED, LETTER('C') },
        { DBT_DEVICEARRIVAL, 0, SHCNE_DRIVEADD, LETTER('C') | LETTER('D') },
    };

    for (size_t i = 0; i < _countof(Cases); i++)
    {
        DEV_BROADCAST_VOLUME Volume = { sizeof(Volume), DBT_DEVTYP_VOLUME, 0, LETTER('D'), Cases[i].Flags };
        DWORD Known = LETTER('C') | LETTER('D');

        Notified.clear();
        DesktopVolumeChange(Cases[i].Event, &Volume, &Known);
        HOST_CHECK(Notified.size() == 1 && Notified[0].Event == Cases[i].Expected && Notified[0].Drive == 'D');
        HOST_CHECK(Known == Cases[i].Known);
    }
}

static void TestMediaEvents(void)
{
    _DESKTOP_VOLUMES Volumes = {};
    HDEVNOTIFY D, E;

    Volumes.Window = WINDOW;
    DrivesPresent = LETTER('C') | LETTER('D') | LETTER('E');
    DesktopVolumeScan(&Volumes, FALSE);
    HOST_CHECK(Watched.empty());
    DesktopVolumesWatchMedia(&Volumes);
    HOST_CHECK(Watched.size() == 2 && OpenHandles == 0);
    D = Volumes.Media[3];
    E = Volumes.Media[4];
    HOST_CHECK(!Volumes.Media[2]);
    HOST_CHECK(D == (HDEVNOTIFY)(INTERFACE_HANDLE + 1 + 0x1000));
    HOST_CHECK(E == (HDEVNOTIFY)(INTERFACE_HANDLE + 0x1000));
    DesktopVolumesWatchMedia(&Volumes);
    HOST_CHECK(Watched.size() == 2);

    /* Removed, inserted */
    HOST_CHECK(Send(&Volumes, D, DesktopMediaRemoval) && Signals == 1);
    CheckAnnounced(&Volumes, { { DBT_DEVICEREMOVECOMPLETE, LETTER('D') } });
    HOST_CHECK(Send(&Volumes, E, DesktopMediaArrival) && Signals == 2);
    CheckAnnounced(&Volumes, { { DBT_DEVICEARRIVAL, LETTER('E') } });
    CheckAnnounced(&Volumes, {});

    /* Exchanged before the thread ran; inserted and removed again before it ran */
    Send(&Volumes, D, DesktopMediaRemoval);
    Send(&Volumes, D, DesktopMediaArrival);
    CheckAnnounced(&Volumes, { { DBT_DEVICEREMOVECOMPLETE, LETTER('D') }, { DBT_DEVICEARRIVAL, LETTER('D') } });
    Send(&Volumes, D, DesktopMediaArrival);
    Send(&Volumes, D, DesktopMediaRemoval);
    CheckAnnounced(&Volumes, { { DBT_DEVICEREMOVECOMPLETE, LETTER('D') } });

    /* Other events and other registrations are not the disc's */
    Signals = 0;
    HOST_CHECK(Send(&Volumes, D, OtherEvent));
    HOST_CHECK(!Send(&Volumes, (HDEVNOTIFY)0x77, DesktopMediaRemoval));
    HOST_CHECK(!Send(&Volumes, NULL, DesktopMediaRemoval));
    HOST_CHECK(!Send(NULL, D, DesktopMediaRemoval));
    HOST_CHECK(Signals == 0);
    CheckAnnounced(&Volumes, {});

    /* A drive that leaves takes its registration along and gets a new one when it returns */
    DrivesPresent &= ~LETTER('D');
    DesktopVolumeScan(&Volumes, TRUE);
    HOST_CHECK(!Volumes.Media[3] && Watched.size() == 1);
    DrivesPresent |= LETTER('D');
    NoInterfaces = TRUE;
    DesktopVolumeScan(&Volumes, TRUE);
    DesktopVolumesWatchMedia(&Volumes);
    HOST_CHECK(!Volumes.Media[3]);
    NoInterfaces = FALSE;
    DesktopVolumesWatchMedia(&Volumes);
    HOST_CHECK(Volumes.Media[3] == D && Watched.size() == 2);

    for (ULONG Drive = 0; Drive < 26; Drive++)
        DesktopVolumeForgetMedia(&Volumes, Drive);
    HOST_CHECK(Watched.empty() && OpenHandles == 0);
}

int main(void)
{
    TestShellEvents();
    TestMediaEvents();
    return HOST_CHECK_DONE();
}
