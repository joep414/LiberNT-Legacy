/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Which drives This PC reads to draw their tiles
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <malloc.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <wctype.h>
#define _tcslen wcslen
#define _memicmp(First, Second, Size) memcmp(First, Second, Size)
#define __MINGW_ATTRIB_UNUSED __attribute__((unused))
#include <hostcheck.h>
#define COBJMACROS
#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winuser.h>
#include <shlwapi.h>
#include <shlobj.h>
#include <atlbase.h>
#include <atlsimpcoll.h>
#undef ATLASSERT
#define ATLASSERT(Condition) HOST_CHECK(Condition)

#define TILE_ICON 40

extern "C"
{
WINBASEAPI VOID WINAPI EnterCriticalSection(LPCRITICAL_SECTION) { }
WINBASEAPI VOID WINAPI LeaveCriticalSection(LPCRITICAL_SECTION) { }
WINBASEAPI VOID WINAPI InitializeCriticalSection(LPCRITICAL_SECTION) { }
WINBASEAPI VOID WINAPI DeleteCriticalSection(LPCRITICAL_SECTION) { }
WINBASEAPI BOOL WINAPI GetModuleHandleExW(DWORD, LPCWSTR, HMODULE *Module) { *Module = NULL; return TRUE; }
}

static ULONG Read;      /* the drives that were read */
static BOOL Empty;

struct DRIVE_ITEM
{
    USHORT cb;
    BYTE Letter;
    USHORT End;
} __attribute__((packed));

static UINT WINAPI TestSize(PCUIDLIST_RELATIVE Item) { return Item->mkid.cb + sizeof(USHORT); }

static PITEMID_CHILD WINAPI TestClone(PCUITEMID_CHILD Item)
{
    PITEMID_CHILD Copy = (PITEMID_CHILD)malloc(TestSize(Item));

    memcpy(Copy, Item, TestSize(Item));
    return Copy;
}

static BYTE Letter(PCUITEMID_CHILD Item) { return ((const DRIVE_ITEM *)Item)->Letter; }
static bool TestIsDrive(PCUITEMID_CHILD Item) { return Letter(Item) != 0; }

static BOOL TestGetDrive(PCUITEMID_CHILD Item, PWSTR Path, UINT Size)
{
    HOST_CHECK(Size >= 4);
    Path[0] = Letter(Item);
    Path[1] = L':';
    Path[2] = L'\\';
    Path[3] = 0;
    return TRUE;
}

static BOOL TestIsFloppy(PCWSTR Path) { return Path[0] == L'A' || Path[0] == L'B'; }

static BOOL WINAPI TestFreeSpace(PCWSTR Path, PULARGE_INTEGER Free, PULARGE_INTEGER Total, PULARGE_INTEGER)
{
    Read |= 1UL << (Path[0] - L'A');
    if (Empty)
        return FALSE;
    Free->QuadPart = 1000;
    Total->QuadPart = 3000;
    return TRUE;
}

static HRESULT WINAPI TestName(LPSTRRET, PCUITEMID_CHILD, PWSTR) { return S_OK; }

#define ILGetSize(Item) TestSize((PCUIDLIST_RELATIVE)(Item))
#define ILClone TestClone
#define ILFree free
#define IsComputerDriveItem TestIsDrive
#define _ILGetDrive TestGetDrive
#define IsDriveFloppyW TestIsFloppy
#define GetDiskFreeSpaceExW TestFreeSpace
#define StrRetToStrNW(Text, Size, Source, Item) (void)((Text)[0] = 0)
#define DestroyIcon(Icon) HOST_CHECK(FALSE)

class CDefView
{
public:
#include "computer_tile_type.h"
    CSimpleArray<COMPUTER_TILE> m_ComputerTiles;

    HICON GetComputerItemIcon(PCUITEMID_CHILD, INT Size, INT &Width, INT &Height) { Width = Height = Size; return NULL; }
    HRESULT GetDetailsByFolderColumn(PCUITEMID_CHILD, UINT, SHELLDETAILS &) { return S_OK; }
    const COMPUTER_TILE *GetComputerTile(PCUITEMID_CHILD pidl, INT iconSize);
};

#include "computer_tile.h"

static const CDefView::COMPUTER_TILE *Tile(CDefView &View, char Drive)
{
    DRIVE_ITEM Item = { FIELD_OFFSET(DRIVE_ITEM, End), (BYTE)Drive, 0 };

    Read = 0;
    return View.GetComputerTile((PCUITEMID_CHILD)&Item, TILE_ICON);
}

int main(void)
{
    CDefView View, Changed;
    const CDefView::COMPUTER_TILE *Found;

    Found = Tile(View, 'C');
    HOST_CHECK(Found && Found->hasSpace && Found->freeBytes.QuadPart == 1000 && Found->totalBytes.QuadPart == 3000);
    HOST_CHECK(Read == 1UL << 2);
    Found = Tile(View, 'C');
    HOST_CHECK(Found && Found->hasSpace && Read == 0);

    /* A read of a floppy drive starts its motor and holds the window up, also without a disk */
    Found = Tile(View, 'A');
    HOST_CHECK(Found && !Found->hasSpace);
    HOST_CHECK_MSG(Read == 0, "A: was read");
    Found = Tile(View, 'B');
    HOST_CHECK(Found && !Found->hasSpace);
    HOST_CHECK_MSG(Read == 0, "B: was read");

    Empty = TRUE;
    Found = Tile(Changed, 'D');
    HOST_CHECK(Found && !Found->hasSpace && Read == 1UL << 3);
    Found = Tile(Changed, 0);
    HOST_CHECK(Found && !Found->hasSpace && Read == 0);
    return HOST_CHECK_DONE();
}
