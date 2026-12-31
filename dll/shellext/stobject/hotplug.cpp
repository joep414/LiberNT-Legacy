/*
 * PROJECT:     ReactOS system libraries
 * LICENSE:     GPL - See COPYING in the top level directory
 * FILE:        dll/shellext/stobject/hotplug.cpp
 * PURPOSE:     Removable devices notification icon handler
 * PROGRAMMERS: Shriraj Sawant a.k.a SR13 <sr.official@hotmail.com>
 */

#include "precomp.h"

#include <atlsimpcoll.h>
#include <dbt.h>
#include <cfgmgr32.h>
#include <shlwapi.h>
#include <winioctl.h>
#include <initguid.h>
#include <devpkey.h>
#include <ntddstor.h>
#include <usbiodef.h>
#include <mmsystem.h>

CSimpleArray<DEVINST> g_devList;
CString g_strHotplugTooltip;
static HICON g_hIconHotplug = NULL;
static CString g_strMenuSel;

typedef enum _HOTPLUG_STATE
{
    HotplugPending,
    HotplugWorking,
    HotplugFailed,
    HotplugGone
} HOTPLUG_STATE;

typedef struct _HOTPLUG_DEVICE
{
    DEVINST DevInst;
    HOTPLUG_STATE OldState;
    HOTPLUG_STATE State;
    BOOL bPresent;
    BOOL bPart;
} HOTPLUG_DEVICE;

static CSimpleArray<HOTPLUG_DEVICE> g_RemovableDevices;

static HOTPLUG_STATE
HotplugGetState(
    _In_ ULONG Status,
    _In_ ULONG Problem)
{
    if (!(Status & DN_HAS_PROBLEM))
        return (Status & DN_STARTED) ? HotplugWorking : HotplugPending;

    switch (Problem)
    {
        case CM_PROB_NOT_CONFIGURED:
        case CM_PROB_REINSTALL:
        case CM_PROB_NEED_RESTART:
            return HotplugPending;
        case CM_PROB_DISABLED:
        case CM_PROB_WILL_BE_REMOVED:
        case CM_PROB_DEVICE_NOT_THERE:
        case CM_PROB_PHANTOM:
        case CM_PROB_HELD_FOR_EJECT:
            return HotplugGone;
        default:
            return HotplugFailed;
    }
}

static BOOL
HotplugIsPartOfParent(
    _In_ DEVINST DevInst)
{
    WCHAR DeviceId[MAX_DEVICE_ID_LEN + 1];
    ULONG Status = 0, Problem = 0, Length = 0;
    DEVINST Parent;

    if (CM_Get_Parent(&Parent, DevInst, 0) != CR_SUCCESS ||
        CM_Get_DevNode_Status(&Status, &Problem, Parent, 0) != CR_SUCCESS ||
        !(Status & DN_REMOVABLE) ||
        CM_Get_Device_IDW(Parent, DeviceId, _countof(DeviceId), 0) != CR_SUCCESS)
    {
        return FALSE;
    }

    return CM_Get_Device_Interface_List_SizeW(&Length, (LPGUID)&GUID_DEVINTERFACE_USB_HUB, DeviceId,
                                              CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS || Length <= 1;
}

static VOID
HotplugTrackDevice(
    _In_ DEVINST DevInst,
    _In_ ULONG Status,
    _In_ ULONG Problem)
{
    HOTPLUG_DEVICE Device = { DevInst, HotplugPending, HotplugPending, TRUE, FALSE };
    HOTPLUG_STATE State = HotplugGetState(Status, Problem);
    int Index;

    if (!(Status & DN_REMOVABLE))
        return;

    for (Index = 0; Index < g_RemovableDevices.GetSize(); Index++)
    {
        if (g_RemovableDevices[Index].DevInst == DevInst)
            break;
    }
    if (Index == g_RemovableDevices.GetSize())
    {
        Device.bPart = HotplugIsPartOfParent(DevInst);
        if (!g_RemovableDevices.Add(Device))
            return;
    }

    g_RemovableDevices[Index].bPresent = TRUE;
    if (State != HotplugPending)
        g_RemovableDevices[Index].State = State;
}

static PCWSTR
HotplugFinishScan(
    _In_ BOOL bFirstScan)
{
    BOOL bConnected = FALSE, bFailed = FALSE, bDisconnected = FALSE;

    for (int Index = g_RemovableDevices.GetSize() - 1; Index >= 0; Index--)
    {
        HOTPLUG_DEVICE &Device = g_RemovableDevices[Index];

        if (!Device.bPresent)
            Device.State = HotplugGone;
        else if (bFirstScan && Device.State == HotplugPending)
            Device.State = HotplugWorking;

        if (Device.State != Device.OldState)
        {
            if (Device.State == HotplugFailed)
                bFailed = TRUE;
            else if (Device.State == HotplugWorking && !Device.bPart)
                bConnected = TRUE;
            else if (Device.OldState != HotplugPending && !Device.bPart)
                bDisconnected = TRUE;
        }

        if (!Device.bPresent)
        {
            g_RemovableDevices.RemoveAt(Index);
            continue;
        }
        Device.OldState = Device.State;
        Device.bPresent = FALSE;
    }

    if (bFirstScan)
        return NULL;
    if (bFailed)
        return L"DeviceFail";
    if (bConnected)
        return L"DeviceConnect";
    return bDisconnected ? L"DeviceDisconnect" : NULL;
}

static BOOL
HotplugRequiresSafeRemoval(
    _In_ DEVINST DevInst,
    _In_ ULONG Problem)
{
    DEVPROP_BOOLEAN Required = DEVPROP_FALSE;
    DEVPROPTYPE Type = DEVPROP_TYPE_EMPTY;
    ULONG Size = sizeof(Required);

    if (Problem != 0)
        return FALSE;
    if (CM_Get_DevNode_PropertyW(DevInst, &DEVPKEY_Device_SafeRemovalRequired, &Type, (PBYTE)&Required, &Size, 0) != CR_SUCCESS)
        return FALSE;
    return Type == DEVPROP_TYPE_BOOLEAN && Size == sizeof(Required) && Required != DEVPROP_FALSE;
}

static DEVINST
HotplugGetEjectTarget(
    _In_ DEVINST DevInst)
{
    DEVINST Node = DevInst, Parent;
    ULONG Capabilities, Size;

    for (;;)
    {
        Capabilities = 0;
        Size = sizeof(Capabilities);
        if (CM_Get_DevNode_Registry_PropertyW(Node, CM_DRP_CAPABILITIES, NULL, &Capabilities, &Size, 0) == CR_SUCCESS &&
            (Capabilities & CM_DEVCAP_REMOVABLE))
        {
            return Node;
        }
        if (CM_Get_Parent(&Parent, Node, 0) != CR_SUCCESS)
            return DevInst;
        Node = Parent;
    }
}

static BOOL
HotplugGetDiskNumber(
    _In_ PCWSTR Path,
    _Out_ PULONG Number)
{
    STORAGE_DEVICE_NUMBER DeviceNumber;
    DWORD Returned = 0;
    HANDLE Handle;
    BOOL Result;

    Handle = CreateFileW(Path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
        return FALSE;
    Result = DeviceIoControl(Handle, IOCTL_STORAGE_GET_DEVICE_NUMBER, NULL, 0, &DeviceNumber, sizeof(DeviceNumber), &Returned, NULL) &&
             Returned >= sizeof(DeviceNumber) && DeviceNumber.DeviceType == FILE_DEVICE_DISK;
    CloseHandle(Handle);
    if (Result)
        *Number = DeviceNumber.DeviceNumber;
    return Result;
}

static VOID
HotplugAppendDrives(
    _In_ DEVINST DevInst,
    _Inout_ CString &Name)
{
    WCHAR DeviceId[MAX_DEVICE_ID_LEN];
    WCHAR Interfaces[1024];
    WCHAR Path[] = L"\\\\.\\?:";
    WCHAR Root[] = L"?:\\";
    CString Drives, Format;
    ULONG Disk, VolumeDisk, Count = 0;
    DWORD Mask;
    UINT Type;

    if (CM_Get_Device_IDW(DevInst, DeviceId, _countof(DeviceId), 0) != CR_SUCCESS)
        return;
    if (CM_Get_Device_Interface_ListW((LPGUID)&GUID_DEVINTERFACE_DISK, DeviceId, Interfaces, _countof(Interfaces),
                                      CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS || !Interfaces[0])
        return;
    if (!HotplugGetDiskNumber(Interfaces, &Disk))
        return;

    Mask = GetLogicalDrives();
    for (WCHAR Letter = L'C'; Letter <= L'Z'; Letter++)
    {
        if (!(Mask & (1UL << (Letter - L'A'))))
            continue;
        Root[0] = Letter;
        Type = GetDriveTypeW(Root);
        if (Type != DRIVE_REMOVABLE && Type != DRIVE_FIXED)
            continue;
        Path[4] = Letter;
        if (!HotplugGetDiskNumber(Path, &VolumeDisk) || VolumeDisk != Disk)
            continue;
        if (Count++)
            Drives += CString(MAKEINTRESOURCEW(IDS_HOTPLUG_COMMA));
        Drives.AppendFormat(L"%c:", Letter);
    }
    if (Count == 0)
        return;
    Format.LoadStringW(Count == 1 ? IDS_HOTPLUG_DRIVE : IDS_HOTPLUG_DRIVES);
    Name.AppendFormat(Format, Drives.GetString());
}

static VOID
HotplugGetDisplayName(
    _In_ DEVINST DevInst,
    _Out_ CString &Name)
{
    WCHAR Buffer[MAX_PATH];
    ULONG Length = sizeof(Buffer);
    CONFIGRET cr;

    cr = CM_Get_DevNode_Registry_PropertyW(DevInst, CM_DRP_FRIENDLYNAME, NULL, Buffer, &Length, 0);
    if (cr != CR_SUCCESS)
    {
        Length = sizeof(Buffer);
        cr = CM_Get_DevNode_Registry_PropertyW(DevInst, CM_DRP_DEVICEDESC, NULL, Buffer, &Length, 0);
    }
    Name = (cr == CR_SUCCESS) ? Buffer : L"Unknown Device";
    HotplugAppendDrives(DevInst, Name);
}

/*++
* @name EnumHotpluggedDevices
*
* Enumerates the connected safely removable devices.
*
* @param devList
*        List of device instances, representing the currently attached devices.
*
* @param bFirstScan
*        TRUE if the devices found are not news to the user, so no sound is played for them.
*
* @return The error code.
*
*--*/
HRESULT EnumHotpluggedDevices(CSimpleArray<DEVINST> &devList, BOOL bFirstScan)
{
    devList.RemoveAll(); // Clear current devList
    HDEVINFO hdev = SetupDiGetClassDevs(NULL, NULL, 0, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    if (INVALID_HANDLE_VALUE == hdev)
        return E_HANDLE;
    SP_DEVINFO_DATA did = { 0 };
    did.cbSize = sizeof(did);

    ULONG Status, Problem;

    // Enumerate all the attached devices.
    for (int idev = 0; SetupDiEnumDeviceInfo(hdev, idev, &did); idev++)
    {
        Status = Problem = 0;
        if (CM_Get_DevNode_Status(&Status, &Problem, did.DevInst, 0) != CR_SUCCESS)
            continue;
        HotplugTrackDevice(did.DevInst, Status, Problem);
        if (HotplugRequiresSafeRemoval(did.DevInst, Problem))
            devList.Add(did.DevInst);
    }
    SetupDiDestroyDeviceInfoList(hdev);

    HRESULT hr = S_OK;
    if (NO_ERROR != GetLastError() && ERROR_NO_MORE_ITEMS != GetLastError())
        hr = E_UNEXPECTED;

    PCWSTR pszSound = HotplugFinishScan(bFirstScan);
    if (pszSound)
        PlaySoundW(pszSound, NULL, SND_ALIAS | SND_ASYNC | SND_NODEFAULT);

    return hr;
}

HRESULT STDMETHODCALLTYPE Hotplug_Init(_In_ CSysTray * pSysTray)
{
    TRACE("Hotplug_Init\n");

    g_hIconHotplug = StoLoadTrayIcon(g_hInstance, IDI_HOTPLUG_OK);
    g_strHotplugTooltip.LoadStringW(IDS_HOTPLUG_REMOVE_1);

    EnumHotpluggedDevices(g_devList, TRUE);

    if (g_devList.GetSize() > 0)
        return pSysTray->NotifyIcon(NIM_ADD, ID_ICON_HOTPLUG, g_hIconHotplug, g_strHotplugTooltip);
    else
        return pSysTray->NotifyIcon(NIM_ADD, ID_ICON_HOTPLUG, g_hIconHotplug, g_strHotplugTooltip, NIS_HIDDEN);
}

HRESULT STDMETHODCALLTYPE Hotplug_Update(_In_ CSysTray * pSysTray)
{
    TRACE("Hotplug_Update\n");
    return S_OK;
}

HRESULT STDMETHODCALLTYPE Hotplug_Shutdown(_In_ CSysTray * pSysTray)
{
    TRACE("Hotplug_Shutdown\n");

    HotplugEndEjectBalloon(pSysTray);

    DestroyIcon(g_hIconHotplug);
    g_hIconHotplug = NULL;

    return pSysTray->NotifyIcon(NIM_DELETE, ID_ICON_HOTPLUG, NULL, NULL);
}

static void _RunHotplug(CSysTray * pSysTray)
{
    pSysTray->RunDll("hotplug.dll", "");
}

static void _ShowContextMenu(CSysTray * pSysTray)
{
    HMENU hPopup = CreatePopupMenu();

    for (INT index = 0; index < g_devList.GetSize(); index++)
    {
        CString dispName;
        CString menuName;
        HotplugGetDisplayName(g_devList[index], dispName);

        menuName.Format(IDS_HOTPLUG_REMOVE_3, dispName.GetString());
        AppendMenuW(hPopup, MF_STRING, index+1, menuName);
        ShellFrame::SetMenuGlyph(hPopup, index + 1, FALSE, L"arrow_eject_20_regular");
    }

    SetForegroundWindow(pSysTray->GetHWnd());
    DWORD flags = TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTALIGN | TPM_BOTTOMALIGN;
    POINT pt;
    GetCursorPos(&pt);

    DWORD id = TrackPopupMenuEx(hPopup, flags,
        pt.x, pt.y,
        pSysTray->GetHWnd(), NULL);

    if (id > 0)
    {
        id--; // since array indices starts from zero.
        HotplugGetDisplayName(g_devList[id], g_strMenuSel);

        CONFIGRET cr = CM_Request_Device_Eject_Ex(HotplugGetEjectTarget(g_devList[id]), 0, 0, 0, 0, 0);
        if (cr != CR_SUCCESS)
        {
            CString strInfo;
            strInfo.Format(L"Problem Ejecting %ls", g_strMenuSel.GetString());
            MessageBox(0, L"The device cannot be stopped right now! Try stopping it again later!", strInfo, MB_OK | MB_ICONEXCLAMATION);
        }
        else
        {
            //MessageBox(0, L"Device ejected successfully!! You can safely remove the device now!", L"Safely Remove Hardware", MB_OK | MB_ICONINFORMATION);
            HotplugShowEjectBalloon(pSysTray, g_strMenuSel);
            g_devList.RemoveAt(id); /* thing is.. even after removing id at this point, the devnode_change occurs after some seconds of sucessful removal
                                       and since pendrive is still plugged in it gets enumerated, if problem number is not filtered.
                                    */
        }
    }

    DestroyMenu(hPopup);
}

static void _ShowContextMenuR(CSysTray * pSysTray)
{
    CString strMenu((LPWSTR)IDS_HOTPLUG_REMOVE_2);
    HMENU hPopup = CreatePopupMenu();
    AppendMenuW(hPopup, MF_STRING, IDS_HOTPLUG_REMOVE_2, strMenu);
    ShellFrame::SetMenuGlyph(hPopup, IDS_HOTPLUG_REMOVE_2, FALSE, L"arrow_eject_20_regular");
    SetMenuDefaultItem(hPopup, IDS_HOTPLUG_REMOVE_2, FALSE);

    SetForegroundWindow(pSysTray->GetHWnd());
    DWORD flags = TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTALIGN | TPM_BOTTOMALIGN;
    POINT pt;
    GetCursorPos(&pt);

    DWORD id = TrackPopupMenuEx(hPopup, flags,
        pt.x, pt.y,
        pSysTray->GetHWnd(), NULL);

    if (id == IDS_HOTPLUG_REMOVE_2)
    {
        _RunHotplug(pSysTray);
    }

    DestroyMenu(hPopup);
}


VOID
HotplugDeviceTimer(
    _In_ CSysTray *pSysTray)
{
    TRACE("HotplugDeviceTimer()\n");

    EnumHotpluggedDevices(g_devList, FALSE);

    if (g_devList.GetSize() > 0 || HotplugEjectBalloonShown())
        pSysTray->NotifyIcon(NIM_MODIFY, ID_ICON_HOTPLUG, g_hIconHotplug, g_strHotplugTooltip);
    else
        pSysTray->NotifyIcon(NIM_MODIFY, ID_ICON_HOTPLUG, g_hIconHotplug, g_strHotplugTooltip, NIS_HIDDEN);
}


HRESULT STDMETHODCALLTYPE Hotplug_Message(_In_ CSysTray * pSysTray, UINT uMsg, WPARAM wParam, LPARAM lParam, LRESULT &lResult)
{
    TRACE("Hotplug_Message uMsg=%d, wParam=%x, lParam=%x\n", uMsg, wParam, lParam);

    switch (uMsg)
    {
        case WM_USER + 220:
            TRACE("Hotplug_Message: WM_USER+220\n");
            if (wParam == HOTPLUG_SERVICE_FLAG)
            {
                if (lParam)
                {
                    pSysTray->EnableService(HOTPLUG_SERVICE_FLAG, TRUE);
                    return Hotplug_Init(pSysTray);
                }
                else
                {
                    pSysTray->EnableService(HOTPLUG_SERVICE_FLAG, FALSE);
                    return Hotplug_Shutdown(pSysTray);
                }
            }
            return S_FALSE;

        case WM_USER + 221:
            TRACE("Hotplug_Message: WM_USER+221\n");
            if (wParam == HOTPLUG_SERVICE_FLAG)
            {
                lResult = (LRESULT)pSysTray->IsServiceEnabled(HOTPLUG_SERVICE_FLAG);
                return S_OK;
            }
            return S_FALSE;

        case WM_TIMER:
            if (wParam == HOTPLUG_TIMER_ID)
            {
                KillTimer(pSysTray->GetHWnd(), HOTPLUG_TIMER_ID);
                _ShowContextMenu(pSysTray);
            }
            else if (wParam == HOTPLUG_DEVICE_TIMER_ID)
            {
                KillTimer(pSysTray->GetHWnd(), HOTPLUG_DEVICE_TIMER_ID);
                HotplugDeviceTimer(pSysTray);
            }
            else if (wParam == HOTPLUG_BALLOON_TIMER_ID)
            {
                HotplugEndEjectBalloon(pSysTray);
                HotplugDeviceTimer(pSysTray);
            }
            break;

        case ID_ICON_HOTPLUG:
            switch (lParam)
            {
                case WM_LBUTTONDOWN:
                    SetTimer(pSysTray->GetHWnd(), HOTPLUG_TIMER_ID, GetDoubleClickTime(), NULL);
                    break;

                case WM_LBUTTONUP:
                    break;

                case WM_LBUTTONDBLCLK:
                    KillTimer(pSysTray->GetHWnd(), HOTPLUG_TIMER_ID);
                    _RunHotplug(pSysTray);
                    break;

                case WM_RBUTTONDOWN:
                    break;

                case WM_RBUTTONUP:
                    _ShowContextMenuR(pSysTray);
                    break;

                case WM_RBUTTONDBLCLK:
                    break;

                case WM_MOUSEMOVE:
                    break;
            }
            return S_OK;

        case WM_DEVICECHANGE:
            switch (wParam)
            {
                case DBT_DEVNODES_CHANGED:
                    TRACE("WM_DEVICECHANGE : DBT_DEVNODES_CHANGED\n");
                    SetTimer(pSysTray->GetHWnd(), HOTPLUG_DEVICE_TIMER_ID, 100, NULL);
                    lResult = true;
                    break;

                case DBT_DEVICEARRIVAL:
                    break;
                case DBT_DEVICEQUERYREMOVE:
                    break;
                case DBT_DEVICEQUERYREMOVEFAILED:
                    break;
                case DBT_DEVICEREMOVECOMPLETE:
                    lResult = true;
                    break;
                case DBT_DEVICEREMOVEPENDING:
                    break;
            }
            return S_OK;

        default:
            TRACE("Hotplug_Message received for unknown ID %d, ignoring.\n");
            return S_FALSE;
    }

    return S_FALSE;
}
