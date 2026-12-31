/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test the text conversion of the structures sent with WM_DEVICECHANGE
 */

#include "precomp.h"
#include <dbt.h>

#define NAME "\\\\?\\Test#Device"
#define NAME_CHARS sizeof(NAME)

typedef union
{
    DEV_BROADCAST_DEVICEINTERFACE_W Interface;
    DEV_BROADCAST_DEVICEINTERFACE_A InterfaceA;
    DEV_BROADCAST_PORT_W Port;
    DEV_BROADCAST_PORT_A PortA;
    DEV_BROADCAST_HANDLE Handle;
    BYTE Bytes[128];
} DEVICE_DATA;

static DEVICE_DATA g_Received;
static ULONG g_Count;
static WPARAM g_Event = DBT_DEVICEARRIVAL;

static LRESULT CALLBACK
DeviceWindowProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_DEVICECHANGE)
    {
        const DEV_BROADCAST_HDR *Header = (const DEV_BROADCAST_HDR *)lParam;

        g_Count++;
        if (Header)
            CopyMemory(&g_Received, Header, min(Header->dbch_size, sizeof(g_Received)));
        return TRUE;
    }
    return IsWindowUnicode(Window) ? DefWindowProcW(Window, Message, wParam, lParam)
                                   : DefWindowProcA(Window, Message, wParam, lParam);
}

typedef enum
{
    SendDirectW,
    SendTimeoutW,
    SendDirectA,
    SendTimeoutA
} SEND_KIND;

typedef struct
{
    HWND Window;
    SEND_KIND Kind;
    LPARAM lParam;
} SEND_CONTEXT;

static DWORD WINAPI
SendThread(PVOID Parameter)
{
    SEND_CONTEXT *Context = Parameter;
    DWORD_PTR Result = 0;

    switch (Context->Kind)
    {
        case SendDirectW:
            SendMessageW(Context->Window, WM_DEVICECHANGE, g_Event, Context->lParam);
            break;
        case SendTimeoutW:
            SendMessageTimeoutW(Context->Window, WM_DEVICECHANGE, g_Event, Context->lParam, SMTO_NORMAL, 5000, &Result);
            break;
        case SendDirectA:
            SendMessageA(Context->Window, WM_DEVICECHANGE, g_Event, Context->lParam);
            break;
        case SendTimeoutA:
            SendMessageTimeoutA(Context->Window, WM_DEVICECHANGE, g_Event, Context->lParam, SMTO_NORMAL, 5000, &Result);
            break;
    }
    return 0;
}

static void
Send(HWND Window, SEND_KIND Kind, const DEVICE_DATA *Data, BOOL OtherThread)
{
    SEND_CONTEXT Context = { Window, Kind, (LPARAM)Data };
    HANDLE Thread;
    MSG Message;

    FillMemory(&g_Received, sizeof(g_Received), 0xcc);
    g_Count = 0;
    if (!OtherThread)
    {
        SendThread(&Context);
    }
    else
    {
        Thread = CreateThread(NULL, 0, SendThread, &Context, 0, NULL);
        ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
        if (!Thread)
            return;
        while (MsgWaitForMultipleObjects(1, &Thread, FALSE, 10000, QS_ALLINPUT) == WAIT_OBJECT_0 + 1)
        {
            while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
                DispatchMessageW(&Message);
        }
        CloseHandle(Thread);
    }
    ok(g_Count == 1, "The window got %lu messages\n", g_Count);
}

static void
CheckInterface(BOOL Wide, DWORD Size)
{
    ok(g_Received.Interface.dbcc_size == Size, "Size is %lu, expected %lu\n", g_Received.Interface.dbcc_size, Size);
    if (Wide)
        ok(!memcmp(g_Received.Interface.dbcc_name, L"" NAME, NAME_CHARS * sizeof(WCHAR)), "The name is not the Unicode one\n");
    else
        ok(!memcmp(g_Received.InterfaceA.dbcc_name, NAME, NAME_CHARS), "The name is not the ANSI one\n");
}

START_TEST(SendMessageDeviceChange)
{
    const DWORD Offset = FIELD_OFFSET(DEV_BROADCAST_DEVICEINTERFACE_W, dbcc_name);
    const DWORD SizeW = Offset + NAME_CHARS * sizeof(WCHAR), SizeA = Offset + NAME_CHARS;
    DEVICE_DATA DataW, DataA, Port, Handle;
    WNDCLASSW ClassW = { 0, DeviceWindowProc };
    WNDCLASSA ClassA = { 0, DeviceWindowProc };
    HWND WindowW, WindowA;
    ULONG Index;

    ClassW.lpszClassName = L"DeviceChangeW";
    ClassA.lpszClassName = "DeviceChangeA";
    RegisterClassW(&ClassW);
    RegisterClassA(&ClassA);
    WindowW = CreateWindowW(L"DeviceChangeW", L"", 0, 0, 0, 0, 0, NULL, NULL, NULL, NULL);
    WindowA = CreateWindowA("DeviceChangeA", "", 0, 0, 0, 0, 0, NULL, NULL, NULL, NULL);
    ok(WindowW && IsWindowUnicode(WindowW), "No Unicode window\n");
    ok(WindowA && !IsWindowUnicode(WindowA), "No ANSI window\n");
    if (!WindowW || !WindowA)
        return;

    ZeroMemory(&DataW, sizeof(DataW));
    DataW.Interface.dbcc_size = SizeW;
    DataW.Interface.dbcc_devicetype = DBT_DEVTYP_DEVICEINTERFACE;
    CopyMemory(DataW.Interface.dbcc_name, L"" NAME, NAME_CHARS * sizeof(WCHAR));
    ZeroMemory(&DataA, sizeof(DataA));
    DataA.InterfaceA.dbcc_size = SizeA;
    DataA.InterfaceA.dbcc_devicetype = DBT_DEVTYP_DEVICEINTERFACE;
    CopyMemory(DataA.InterfaceA.dbcc_name, NAME, NAME_CHARS);

    /* A message that goes through the kernel is converted for the window */
    for (Index = 0; Index < 2; Index++)
    {
        Send(WindowA, SendTimeoutW, &DataW, Index);
        CheckInterface(FALSE, SizeW);
        Send(WindowW, SendTimeoutW, &DataW, Index);
        CheckInterface(TRUE, SizeW);
        Send(WindowA, SendTimeoutA, &DataA, Index);
        CheckInterface(FALSE, SizeW);
        Send(WindowW, SendTimeoutA, &DataA, Index);
        CheckInterface(TRUE, SizeW);
    }
    Send(WindowA, SendDirectW, &DataW, TRUE);
    CheckInterface(FALSE, SizeW);
    Send(WindowW, SendDirectA, &DataA, TRUE);
    CheckInterface(TRUE, SizeW);

    /* A direct call of the procedure is not */
    Send(WindowA, SendDirectW, &DataW, FALSE);
    CheckInterface(TRUE, SizeW);
    Send(WindowW, SendDirectA, &DataA, FALSE);
    CheckInterface(FALSE, SizeA);

    /* The name of a port is converted too */
    ZeroMemory(&Port, sizeof(Port));
    Port.Port.dbcp_size = FIELD_OFFSET(DEV_BROADCAST_PORT_W, dbcp_name) + sizeof(L"COM7");
    Port.Port.dbcp_devicetype = DBT_DEVTYP_PORT;
    CopyMemory(Port.Port.dbcp_name, L"COM7", sizeof(L"COM7"));
    Send(WindowA, SendTimeoutW, &Port, TRUE);
    ok(g_Received.Port.dbcp_size == Port.Port.dbcp_size, "Size is %lu\n", g_Received.Port.dbcp_size);
    ok(!memcmp(g_Received.PortA.dbcp_name, "COM7", sizeof("COM7")), "The port name is not the ANSI one\n");

    /* A custom event has data before its name */
    ZeroMemory(&Handle, sizeof(Handle));
    Handle.Handle.dbch_size = FIELD_OFFSET(DEV_BROADCAST_HANDLE, dbch_data) + 4 + sizeof(L"Name");
    Handle.Handle.dbch_devicetype = DBT_DEVTYP_HANDLE;
    Handle.Handle.dbch_nameoffset = 4;
    CopyMemory(Handle.Handle.dbch_data, "\1\2\3\4", 4);
    CopyMemory(Handle.Handle.dbch_data + 4, L"Name", sizeof(L"Name"));
    g_Event = DBT_CUSTOMEVENT;
    Send(WindowA, SendTimeoutW, &Handle, TRUE);
    ok(!memcmp(g_Received.Handle.dbch_data, "\1\2\3\4Name", sizeof("\1\2\3\4Name")), "The handle data is wrong\n");
    Handle.Handle.dbch_nameoffset = -1;
    Send(WindowA, SendTimeoutW, &Handle, TRUE);
    ok(!memcmp(&g_Received, &Handle, Handle.Handle.dbch_size), "Data without a name was changed\n");

    DestroyWindow(WindowA);
    DestroyWindow(WindowW);
}
