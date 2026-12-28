/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     When the lock screen picture is freed and when it is loaded again
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "shim.h"

#define MAX_PATH 260
#define ZeroMemory(dst, size) memset(dst, 0, size)
#define _wcsicmp wcscasecmp
#define _countof(array) (sizeof(array) / sizeof((array)[0]))
#define DeleteObject TestDeleteObject

typedef void *HBITMAP;
typedef int INT;
typedef struct { DWORD dwLowDateTime, dwHighDateTime; } FILETIME;
typedef struct
{
    DWORD dwFileAttributes;
    FILETIME ftCreationTime, ftLastAccessTime, ftLastWriteTime;
    DWORD nFileSizeHigh, nFileSizeLow;
} WIN32_FILE_ATTRIBUTE_DATA;
typedef struct { int Width, Height; uint32_t *Pixels; } SOFT_BACKDROP;
typedef uint32_t UINT32;

#include "winwlx_actions.h"
#include "logonui_modes.h"
#include "backdrop_types.h"

typedef struct Backdrop Backdrop;
static Backdrop g_Backdrops[2];
static const Backdrop *g_LockBackdrop;
static int Deleted;

static BOOL TestDeleteObject(HBITMAP Bitmap)
{
    assert(Bitmap);
    Deleted++;
    return TRUE;
}

static uint32_t Working[2], Stored[2];
static BOOL ScreenRefuses, DibRefuses, CopyRefuses;
static int Copies;

static HBITMAP CreateScreenBitmap(int Width, int Height)
{
    assert(Width == 1280 && Height == 800);
    return ScreenRefuses ? NULL : &Stored[0];
}

static HBITMAP CreateDib(int Width, int Height, UINT32 **Bits)
{
    assert(Width == 1280 && Height == 800);
    *Bits = DibRefuses ? NULL : &Working[0];
    return *Bits;
}

static BOOL CopyBitmap(HBITMAP To, HBITMAP From, int Width, int Height)
{
    assert(To && From && To != From && Width == 1280 && Height == 800);
    Copies++;
    return !CopyRefuses;
}

#include "backdrop_release.h"

static void TestDone(void)
{
    INT Action;

    assert(BackdropsDone(LogonUiSignIn, WLX_SAS_ACTION_LOGON));
    assert(BackdropsDone(LogonUiUnlock, WLX_SAS_ACTION_UNLOCK_WKSTA));
    assert(!BackdropsDone(LogonUiSignIn, WLX_SAS_ACTION_NONE));
    assert(!BackdropsDone(LogonUiUnlock, WLX_SAS_ACTION_NONE));
    assert(!BackdropsDone(LogonUiOptions, WLX_SAS_ACTION_LOCK_WKSTA));
    assert(BackdropsDone(LogonUiOptions, WLX_SAS_ACTION_NONE));
    assert(BackdropsDone(LogonUiOptions, WLX_SAS_ACTION_TASKLIST));
    for (Action = WLX_SAS_ACTION_LOGON; Action <= WLX_SAS_ACTION_SWITCH_CONSOLE; Action++)
    {
        assert(!BackdropsDone(LogonUiNotice, Action));
        assert(!BackdropsDone(LogonUiLockedNotice, Action));
    }
}

static UINT32 Grid[2];

static void Fill(void)
{
    int i;

    Deleted = Copies = 0;
    ScreenRefuses = DibRefuses = CopyRefuses = FALSE;
    for (i = 0; i < 2; i++)
    {
        g_Backdrops[i].Width = 1280;
        g_Backdrops[i].Height = 800;
        g_Backdrops[i].Sharp = &Grid[i];
        g_Backdrops[i].SharpBits = &Grid[i];
        g_Backdrops[i].Kept = NULL;
        g_Backdrops[i].Blur.Pixels = &Grid[i];
    }
}

static BOOL HasWorkingCopy(int Index)
{
    assert(g_Backdrops[Index].Blur.Pixels == &Grid[Index]);
    assert(!g_Backdrops[Index].Sharp == !g_Backdrops[Index].SharpBits);
    return g_Backdrops[Index].Sharp != NULL;
}

static void TestRelease(void)
{
    int Used;

    Fill();
    ReleaseBackdrops(NULL);
    assert(Deleted == 2 && !HasWorkingCopy(0) && !HasWorkingCopy(1) && !Copies);
    ReleaseBackdrops(NULL);
    assert(Deleted == 2);

    for (Used = 0; Used < 2; Used++)
    {
        g_LockBackdrop = &g_Backdrops[Used];
        Fill();
        ReleaseBackdrops(BackdropToKeep(LogonUiUnlock));
        assert(Deleted == 2 && Copies == 1 && !HasWorkingCopy(Used) && !HasWorkingCopy(!Used));
        assert(g_Backdrops[Used].Kept == &Stored[0] && !g_Backdrops[!Used].Kept);
        ReleaseBackdrops(BackdropToKeep(LogonUiOptions));
        assert(Deleted == 2 && Copies == 1 && g_Backdrops[Used].Kept);
        ReleaseBackdrops(BackdropToKeep(LogonUiSignIn));
        assert(Deleted == 3 && !g_Backdrops[Used].Kept);
    }

    g_LockBackdrop = NULL;
    Fill();
    ReleaseBackdrops(BackdropToKeep(LogonUiOptions));
    assert(Deleted == 2 && !Copies);
}

static void TestStore(void)
{
    Backdrop *Entry = &g_Backdrops[0];

    Fill();
    ScreenRefuses = TRUE;
    StoreSharp(Entry);
    assert(HasWorkingCopy(0) && !Entry->Kept && !Deleted && !Copies);

    Fill();
    CopyRefuses = TRUE;
    StoreSharp(Entry);
    assert(HasWorkingCopy(0) && !Entry->Kept && Deleted == 1);

    Fill();
    StoreSharp(Entry);
    assert(RestoreSharp(Entry) && Entry->Sharp == &Working[0] && Entry->SharpBits == &Working[0]);
    assert(Copies == 2 && Entry->Kept == &Stored[0]);
    assert(RestoreSharp(Entry) && Copies == 2);
    StoreSharp(Entry);
    assert(Copies == 2 && !HasWorkingCopy(0) && Entry->Kept);

    DibRefuses = TRUE;
    assert(!RestoreSharp(Entry) && !HasWorkingCopy(0));
    DibRefuses = FALSE;
    CopyRefuses = TRUE;
    assert(!RestoreSharp(Entry) && !HasWorkingCopy(0));
    ReleaseBackdrop(Entry);
    assert(!Entry->Kept && !RestoreSharp(Entry));
}

static void TestCurrent(void)
{
    WIN32_FILE_ATTRIBUTE_DATA File = {0}, Other;
    UINT32 Grid;
    Backdrop Entry;

    memset(&Entry, 0, sizeof(Entry));
    File.ftLastWriteTime.dwLowDateTime = 5;
    File.ftLastWriteTime.dwHighDateTime = 6;
    File.nFileSizeLow = 7;
    wcscpy(Entry.Path, L"C:\\one.png");
    Entry.Written = File.ftLastWriteTime;
    Entry.SizeLow = 7;
    Entry.Width = 1280;
    Entry.Height = 800;
    assert(!BackdropCurrent(&Entry, L"C:\\one.png", &File, 1280, 800, FALSE));
    Entry.Blur.Pixels = &Grid;
    assert(BackdropCurrent(&Entry, L"c:\\ONE.png", &File, 1280, 800, FALSE));
    assert(BackdropCurrent(&Entry, L"C:\\one.png", &File, 1920, 1080, FALSE));
    assert(!BackdropCurrent(&Entry, L"C:\\one.png", &File, 1280, 800, TRUE));
    Entry.Kept = &Grid;
    assert(BackdropCurrent(&Entry, L"C:\\one.png", &File, 1280, 800, TRUE));
    assert(!BackdropCurrent(&Entry, L"C:\\one.png", &File, 1920, 800, TRUE));
    Entry.Kept = NULL;
    Entry.Sharp = &Grid;
    assert(BackdropCurrent(&Entry, L"C:\\one.png", &File, 1280, 800, TRUE));
    assert(!BackdropCurrent(&Entry, L"C:\\one.png", &File, 1920, 800, TRUE));
    assert(!BackdropCurrent(&Entry, L"C:\\one.png", &File, 1280, 1080, TRUE));
    assert(!BackdropCurrent(&Entry, L"C:\\two.png", &File, 1280, 800, TRUE));
    Other = File;
    Other.ftLastWriteTime.dwLowDateTime++;
    assert(!BackdropCurrent(&Entry, L"C:\\one.png", &Other, 1280, 800, FALSE));
    Other = File;
    Other.ftLastWriteTime.dwHighDateTime++;
    assert(!BackdropCurrent(&Entry, L"C:\\one.png", &Other, 1280, 800, FALSE));
    Other = File;
    Other.nFileSizeLow++;
    assert(!BackdropCurrent(&Entry, L"C:\\one.png", &Other, 1280, 800, FALSE));
    Other = File;
    Other.nFileSizeHigh++;
    assert(!BackdropCurrent(&Entry, L"C:\\one.png", &Other, 1280, 800, FALSE));
}

int main(void)
{
    TestDone();
    TestRelease();
    TestStore();
    TestCurrent();
    return 0;
}
