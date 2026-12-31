/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The Start menu and the taskbar get new icons when the color depth changes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <set>
#include <vector>

typedef int BOOL, INT;
typedef unsigned int UINT;
typedef unsigned long long ULONGLONG;
typedef size_t SIZE_T;
typedef uintptr_t WPARAM;
typedef intptr_t LPARAM, LRESULT;
typedef void *HANDLE, *HICON, *HDC, *HBITMAP, *HINSTANCE;
struct SIZE { INT cx, cy; };
#define VOID void
#define TRUE 1
#define FALSE 0
#define BITSPIXEL 12
#define WM_SYSCOLORCHANGE 0x15
#define IMAGE_ICON 1
#define LR_DEFAULTCOLOR 0
#define IDI_FLU_SEARCHREG 1
#define MAKEINTRESOURCEW(Id) (Id)

static int Checks, Failures;
#define CHECK(Condition) \
    do { Checks++; if (!(Condition)) { Failures++; printf("%d: %s\n", __LINE__, #Condition); } } while (0)

static INT Depth = 32, ListDepth = 32, Refreshes;
static std::set<HANDLE> Icons;
static uintptr_t NextHandle = 1;
static HINSTANCE hExplorerInstance;

/* The icons come from the image lists of the shell */
static HICON MakeIcon()
{
    CHECK(ListDepth == Depth);
    return *Icons.insert((HANDLE)NextHandle++).first;
}

static BOOL DestroyIcon(HICON Icon) { CHECK(Icons.erase(Icon) == 1); return TRUE; }
static BOOL FileIconInit(BOOL Full) { CHECK(Full); ListDepth = Depth; return TRUE; }
static INT ShellScreenDepth() { return Depth; }
static INT GetDeviceCaps(HDC, INT Index) { CHECK(Index == BITSPIXEL); return Depth; }
static HANDLE LoadImageW(HINSTANCE, INT, UINT, INT, INT, UINT) { return MakeIcon(); }
static INT Sc(INT Value) { return Value; }
static INT Bitmaps;
static HBITMAP CreateCompatibleBitmap(HDC, INT, INT) { Bitmaps++; return (HBITMAP)NextHandle++; }

struct CStringW { void Empty() { } };
template<class T> struct CAtlArray : std::vector<T>
{
    SIZE_T GetCount() const { return this->size(); }
    void SetCount(SIZE_T Count) { this->resize(Count); }
};

#include "icon_depth_item.h"

static HICON SM2LoadLinkIcon(const CStringW &) { return MakeIcon(); }
static HICON SM2LoadSizedIcon(const CStringW &, INT) { return MakeIcon(); }

struct StartMenu
{
    SM2ITEM m_Root, *m_pCommand = NULL, *m_pEzSettings = NULL;
    CAtlArray<SM2ITEM *> m_RecentExecutables, m_PinItems, m_RecentFiles, m_Recent;
    HICON m_hSearchIcon = NULL;
    BOOL m_bEarzu = TRUE, m_bStaticValid = TRUE;
    INT m_IconDepth = 32, m_BufferDepth = 0, Invalidated = 0;
    SIZE m_size = { 100, 100 }, m_BufferSize = { 0, 0 };
    HBITMAP m_hbmStatic = NULL, m_hbmFrame = NULL;

    void InvalidateRect(const void *, BOOL) { Invalidated++; }
    void FreeBuffers() { m_hbmStatic = m_hbmFrame = NULL; }
#include "icon_depth_menu.h"
};

struct TASK_GROUP { TASK_GROUP *Next; BOOL IsPinned; HICON hPinnedIcon; };
typedef TASK_GROUP *PTASK_GROUP;

struct TaskSwitch
{
    PTASK_GROUP m_TaskGroups = NULL;
    INT m_IconDepth = 32, Invalidated = 0;
    BOOL Asking = FALSE;

    void InvalidateRect(const void *, BOOL) { Invalidated++; }
    BOOL DeferWhileAskingForIcon(UINT, WPARAM, LPARAM) { return Asking; }
    void RefreshTaskButtons()
    {
        Refreshes++;
        for (PTASK_GROUP Group = m_TaskGroups; Group; Group = Group->Next)
        {
            if (Group->IsPinned && !Group->hPinnedIcon)
                Group->hPinnedIcon = MakeIcon();
        }
    }
#include "icon_depth_tasks.h"
};

static void Fill(SM2ITEM *Item)
{
    Item->hSmallIcon = MakeIcon();
    Item->hLargeIcon = MakeIcon();
    Item->hTileIcon = MakeIcon();
    Item->bSmallTried = TRUE;
}

static BOOL Dropped(const SM2ITEM *Item)
{
    return !Item->hSmallIcon && !Item->hLargeIcon && !Item->hTileIcon && !Item->bSmallTried;
}

static void CheckStartMenu()
{
    StartMenu Menu;
    SM2ITEM Program, Pin, File, Command, Settings;
    SM2ITEM *Folder = new SM2ITEM, *Link = new SM2ITEM;
    BOOL Handled = TRUE;

    Folder->Children.push_back(Link);
    Menu.m_Root.Children.push_back(Folder);
    Menu.m_RecentExecutables.push_back(&Program);
    Menu.m_PinItems.push_back(&Pin);
    Menu.m_RecentFiles.push_back(&File);
    Menu.m_pCommand = &Command;
    Menu.m_pEzSettings = &Settings;
    Menu.m_Recent.push_back(Link);
    for (SM2ITEM *Item : { Folder, Link, &Program, &Pin, &File, &Command, &Settings })
        Fill(Item);
    Menu.LoadSearchIcon();
    HICON Search = Menu.m_hSearchIcon, Large = Link->hLargeIcon;

    /* Other colors at the same depth keep the icons */
    Menu.OnSysColorChange(WM_SYSCOLORCHANGE, 0, 0, Handled);
    CHECK(!Handled && Link->hLargeIcon == Large && Menu.m_hSearchIcon == Search && !Menu.Invalidated);

    Depth = 8;
    Menu.OnSysColorChange(WM_SYSCOLORCHANGE, 0, 0, Handled);
    CHECK(Dropped(Folder) && Dropped(&Program) && Dropped(&Pin) && Dropped(&File));
    CHECK(Dropped(&Command) && Dropped(&Settings));
    /* Nothing else loads the icons of the grid */
    CHECK(Link->hLargeIcon && Link->hLargeIcon != Large && Link->hTileIcon && !Link->hSmallIcon);
    CHECK(Menu.m_hSearchIcon && Menu.m_hSearchIcon != Search);
    CHECK(!Menu.m_bStaticValid && Menu.Invalidated == 1);
    CHECK(Icons.size() == 3);

    /* The menu is drawn in bitmaps of the depth of the screen */
    Bitmaps = 0;
    Menu.EnsureBuffers(NULL);
    Menu.EnsureBuffers(NULL);
    CHECK(Bitmaps == 2);
    Depth = 32;
    Menu.EnsureBuffers(NULL);
    CHECK(Bitmaps == 4);

    Menu.OnSysColorChange(WM_SYSCOLORCHANGE, 0, 0, Handled);
    DestroyIcon(Menu.m_hSearchIcon);
}

static void CheckTaskbar()
{
    HICON Pinned = MakeIcon();
    TASK_GROUP Running = { NULL, FALSE, NULL }, Pin = { &Running, TRUE, Pinned };
    TaskSwitch Tasks;
    BOOL Handled = TRUE;

    Tasks.m_TaskGroups = &Pin;
    Tasks.OnSysColorChange(WM_SYSCOLORCHANGE, 0, 0, Handled);
    CHECK(!Handled && Pin.hPinnedIcon == Pinned && !Refreshes);

    /* The groups are in use while a window is asked for its icon, so the message comes again later */
    Depth = 16;
    Tasks.Asking = TRUE;
    Tasks.OnSysColorChange(WM_SYSCOLORCHANGE, 0, 0, Handled);
    CHECK(Pin.hPinnedIcon == Pinned && !Refreshes);

    Tasks.Asking = FALSE;
    Tasks.OnSysColorChange(WM_SYSCOLORCHANGE, 0, 0, Handled);
    CHECK(Pin.hPinnedIcon && Pin.hPinnedIcon != Pinned && !Running.hPinnedIcon);
    CHECK(Refreshes == 1 && Tasks.Invalidated == 1);
    DestroyIcon(Pin.hPinnedIcon);
}

int main()
{
    CheckStartMenu();
    CHECK(Icons.empty());
    CheckTaskbar();
    CHECK(Icons.empty());
    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
