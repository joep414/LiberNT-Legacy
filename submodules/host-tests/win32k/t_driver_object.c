/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A display driver stays loaded while a process holds one of its DRIVEROBJs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/gdi/eng/driverobj.c"
#include <hostrt.h>

static LDEVOBJ Driver, OtherDriver;
static PDEVOBJ Pdev;
static EDRIVEROBJ Object;
static BOOL Allocates;
static ULONG Freed, References, RefusedFrees;

VOID LDEVOBJ_vReference(PLDEVOBJ pldev) { pldev->cRefs++; }
VOID APIENTRY EngUnloadImage(HANDLE hModule) { HOST_CHECK(((PLDEVOBJ)hModule)->cRefs != 0); ((PLDEVOBJ)hModule)->cRefs--; }
POBJ NTAPI GDIOBJ_AllocObjWithHandle(ULONG ObjectType, ULONG cjSize)
{
    RtlZeroMemory(&Object, sizeof(Object));
    Object.baseobj.hHmgr = (HGDIOBJ)(ULONG_PTR)0x1c0010;
    return Allocates ? &Object.baseobj : NULL;
}
PVOID NTAPI GDIOBJ_TryLockObject(HGDIOBJ hobj, UCHAR objt) { return &Object; }
VOID NTAPI GDIOBJ_vUnlockObject(POBJ pobj) { }
VOID NTAPI GDIOBJ_vDeleteObject(POBJ pobj) { DRIVEROBJ_vCleanup(pobj); }

static BOOL CALLBACK Free(DRIVEROBJ *pdo)
{
    References = Driver.cRefs;
    if (RefusedFrees)
    {
        RefusedFrees--;
        return FALSE;
    }
    Freed++;
    return TRUE;
}

static HDRVOBJ Create(FREEOBJPROC Proc)
{
    Driver.cRefs = OtherDriver.cRefs = 1;
    Freed = References = 0;
    Pdev.pldev = &Driver;
    return EngCreateDriverObj(&Object, Proc, (HDEV)&Pdev);
}

int main(void)
{
    HDRVOBJ hdo;

    HOST_CHECK(Create(Free) == NULL);
    HOST_CHECK(Driver.cRefs == 1);
    Allocates = TRUE;

    HOST_CHECK(Create(Free) != NULL);
    HOST_CHECK(Driver.cRefs == 2);
    Pdev.pldev = &OtherDriver;
    DRIVEROBJ_vCleanup(&Object);
    HOST_CHECK(Freed == 1 && References == 2);
    HOST_CHECK(Driver.cRefs == 1 && OtherDriver.cRefs == 1);

    HOST_CHECK(Create(NULL) != NULL);
    DRIVEROBJ_vCleanup(&Object);
    HOST_CHECK(Driver.cRefs == 1);

    hdo = Create(Free);
    HOST_CHECK(EngDeleteDriverObj(hdo, TRUE, FALSE));
    HOST_CHECK(Freed == 1 && Driver.cRefs == 1);

    hdo = Create(Free);
    HOST_CHECK(EngDeleteDriverObj(hdo, FALSE, FALSE));
    HOST_CHECK(Freed == 0 && Driver.cRefs == 1);

    hdo = Create(Free);
    RefusedFrees = 1;
    HOST_CHECK(!EngDeleteDriverObj(hdo, TRUE, FALSE));
    HOST_CHECK(Freed == 0 && Driver.cRefs == 2);
    return HOST_CHECK_DONE();
}
