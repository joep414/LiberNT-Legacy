/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A removable device plays one sound when it starts working, fails or goes away
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <string.h>
#include <wchar.h>
#include <initializer_list>
#include <vector>
#include "hostcheck.h"

unsigned int HostChecks, HostCheckFailures;

typedef int BOOL;
typedef uint32_t ULONG, DEVINST;
typedef const wchar_t *PCWSTR;
#define VOID void
#define TRUE 1
#define FALSE 0
#define _In_
#define DN_STARTED 0x00000008
#define DN_HAS_PROBLEM 0x00000400
#define DN_REMOVABLE 0x00004000
#define CM_PROB_NOT_CONFIGURED 0x01
#define CM_PROB_FAILED_START 0x0A
#define CM_PROB_NEED_RESTART 0x0E
#define CM_PROB_REINSTALL 0x12
#define CM_PROB_WILL_BE_REMOVED 0x15
#define CM_PROB_DISABLED 0x16
#define CM_PROB_DEVICE_NOT_THERE 0x18
#define CM_PROB_FAILED_INSTALL 0x1C
#define CM_PROB_PHANTOM 0x2D
#define CM_PROB_HELD_FOR_EJECT 0x2F

template<class T> class CSimpleArray
{
    std::vector<T> Items;

public:
    BOOL Add(const T &Item) { Items.push_back(Item); return TRUE; }
    int GetSize() const { return (int)Items.size(); }
    T &operator[](int Index) { return Items.at(Index); }
    BOOL RemoveAt(int Index) { Items.erase(Items.begin() + Index); return TRUE; }
};

typedef wchar_t WCHAR, *PWSTR;
typedef int CONFIGRET;
typedef struct { int Id; } GUID, *LPGUID;
#define CR_SUCCESS 0
#define CR_NO_SUCH_DEVNODE 0x0D
#define MAX_DEVICE_ID_LEN 200
#define CM_GET_DEVICE_INTERFACE_LIST_PRESENT 0
#define _countof(Array) (sizeof(Array) / sizeof((Array)[0]))

static const GUID GUID_DEVINTERFACE_USB_HUB = { 1 };
static const DEVINST Hub = 2, Stick = 20, StickDisk = 21, Port = 1;

static DEVINST ParentOf(DEVINST Node)
{
    return Node == StickDisk ? Stick : Node == Port ? 0 : Node == Hub ? Port : Hub;
}

static CONFIGRET CM_Get_Parent(DEVINST *Parent, DEVINST Node, ULONG)
{
    *Parent = ParentOf(Node);
    return *Parent ? CR_SUCCESS : CR_NO_SUCH_DEVNODE;
}

static CONFIGRET CM_Get_DevNode_Status(ULONG *Status, ULONG *Problem, DEVINST Node, ULONG)
{
    *Status = DN_STARTED | (Node == Port ? 0 : DN_REMOVABLE);
    *Problem = 0;
    return CR_SUCCESS;
}

static CONFIGRET CM_Get_Device_IDW(DEVINST Node, PWSTR Id, ULONG Length, ULONG)
{
    swprintf(Id, Length, L"%u", Node);
    return CR_SUCCESS;
}

static CONFIGRET CM_Get_Device_Interface_List_SizeW(ULONG *Length, LPGUID Guid, PWSTR Id, ULONG)
{
    *Length = Guid->Id == GUID_DEVINTERFACE_USB_HUB.Id && !wcscmp(Id, L"2") ? 30 : 1;
    return CR_SUCCESS;
}

#include "device.inc"

struct DEVICE
{
    DEVINST DevInst;
    ULONG Status, Problem;
};

static const ULONG Fixed = DN_STARTED, Working = DN_REMOVABLE | DN_STARTED, Starting = DN_REMOVABLE,
                   Broken = DN_REMOVABLE | DN_HAS_PROBLEM;

static void Scan(const char *What, std::initializer_list<DEVICE> Devices, PCWSTR Expected, BOOL Quiet = FALSE)
{
    PCWSTR Sound;

    for (const DEVICE &Device : Devices)
        HotplugTrackDevice(Device.DevInst, Device.Status, Device.Problem);
    Sound = HotplugFinishScan(Quiet);
    HOST_CHECK_MSG(!wcscmp(Sound ? Sound : L"", Expected), "%s: played '%ls'", What, Sound ? Sound : L"");
}

int main()
{
    Scan("at sign-in", {{1, Fixed, 0}, {2, Working, 0}, {3, Starting, 0}, {4, Broken, CM_PROB_FAILED_START}}, L"", TRUE);
    Scan("a device that was starting at sign-in", {{1, Fixed, 0}, {2, Working, 0}, {3, Working, 0},
         {4, Broken, CM_PROB_FAILED_START}}, L"");
    Scan("two gone together", {{1, Fixed, 0}, {2, Working, 0}}, L"DeviceDisconnect");
    Scan("nothing changed", {{1, Fixed, 0}, {2, Working, 0}}, L"");
    Scan("a device inside the computer", {{1, Fixed, 0}, {2, Working, 0}, {9, Fixed, 0}}, L"");
    Scan("a device inside the computer gone", {{1, Fixed, 0}, {2, Working, 0}}, L"");

    Scan("plugged in, no driver yet", {{2, Working, 0}, {5, Broken, CM_PROB_NOT_CONFIGURED}}, L"");
    Scan("driver being started", {{2, Working, 0}, {5, Starting, 0}}, L"");
    Scan("works now", {{2, Working, 0}, {5, Working, 0}}, L"DeviceConnect");
    Scan("driver replaced", {{2, Working, 0}, {5, Broken, CM_PROB_REINSTALL}}, L"");
    Scan("works again", {{2, Working, 0}, {5, Working, 0}}, L"");
    Scan("ejected", {{2, Working, 0}, {5, Broken, CM_PROB_HELD_FOR_EJECT}}, L"DeviceDisconnect");
    Scan("unplugged after it was ejected", {{2, Working, 0}}, L"");
    Scan("plugged in again", {{2, Working, 0}, {5, Working, 0}}, L"DeviceConnect");
    Scan("disabled", {{2, Working, 0}, {5, Broken, CM_PROB_DISABLED}}, L"DeviceDisconnect");
    Scan("enabled", {{2, Working, 0}, {5, Working, 0}}, L"DeviceConnect");

    Scan("no driver was found", {{2, Working, 0}, {5, Working, 0}, {6, Broken, CM_PROB_FAILED_INSTALL}}, L"DeviceFail");
    Scan("still no driver", {{2, Working, 0}, {5, Working, 0}, {6, Broken, CM_PROB_FAILED_INSTALL}}, L"");
    Scan("one fails and one starts", {{2, Working, 0}, {5, Broken, CM_PROB_FAILED_START}, {6, Working, 0}}, L"DeviceFail");
    Scan("one starts and one is gone", {{2, Working, 0}, {5, Working, 0}}, L"DeviceConnect");
    Scan("never started", {{2, Working, 0}, {5, Working, 0}, {7, Starting, 0}}, L"");
    Scan("gone before it started", {{2, Working, 0}, {5, Working, 0}}, L"");

    Scan("a stick on an external hub", {{2, Working, 0}, {5, Working, 0}, {Stick, Working, 0}}, L"DeviceConnect");
    Scan("its disk being installed", {{2, Working, 0}, {5, Working, 0}, {Stick, Working, 0}, {StickDisk, Starting, 0}}, L"");
    Scan("its disk works", {{2, Working, 0}, {5, Working, 0}, {Stick, Working, 0}, {StickDisk, Working, 0}}, L"");
    Scan("its disk is gone", {{2, Working, 0}, {5, Working, 0}, {Stick, Working, 0}}, L"");
    Scan("its disk fails", {{2, Working, 0}, {5, Working, 0}, {Stick, Working, 0},
         {StickDisk, Broken, CM_PROB_FAILED_START}}, L"DeviceFail");
    Scan("the stick is gone", {{2, Working, 0}, {5, Working, 0}}, L"DeviceDisconnect");
    return HOST_CHECK_DONE();
}
