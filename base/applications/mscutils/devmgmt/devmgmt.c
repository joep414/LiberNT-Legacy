/*
 * PROJECT:     ReactOS Device Management
 * LICENSE:     GPL - See COPYING in the top level directory
 * FILE:        base/applications/mscutils/devmgmt/devmgmt.c
 * PURPOSE:     Bootstrap for the device manager
 * COPYRIGHT:   Copyright 2006 Ged Murphy <gedmurphy@gmail.com>
 */

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winreg.h>
#include <winuser.h>

#include <cfgmgr32.h>
#include <devmgr.h>
#include <libernt/mmcview.h>

int WINAPI
wWinMain(HINSTANCE hThisInstance,
         HINSTANCE hPrevInstance,
         LPWSTR lpCmdLine,
         int nCmdShow)
{
    HWND hParent;

    if (!MmcGetViewParent(lpCmdLine, &hParent))
        return ERROR_INVALID_WINDOW_HANDLE;

    if (!DeviceManager_ExecuteW(hParent,
                                hThisInstance,
                                NULL,
                                nCmdShow))
    {
        return GetLastError();
    }

    return 0;
}
