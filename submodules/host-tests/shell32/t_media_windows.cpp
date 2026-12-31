/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Windows on a drive show the files and the name of the disc that is in it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <string.h>
#include <hostcheck.h>
#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>

typedef const char *PCIDLIST_ABSOLUTE;

static BOOL ILIsEqual(PCIDLIST_ABSOLUTE One, PCIDLIST_ABSOLUTE Two) { return !strcmp(One, Two); }

static BOOL ILIsParent(PCIDLIST_ABSOLUTE Parent, PCIDLIST_ABSOLUTE Child, BOOL Immediate)
{
    HOST_CHECK(!Immediate);
    return !strncmp(Parent, Child, strlen(Parent));
}

struct CDefView
{
    PCIDLIST_ABSOLUTE m_pidlParent;
    int Refreshes, Repaints, Status;
    void Refresh() { Refreshes++; }
    void LV_RefreshItems() { Repaints++; }
    void UpdateStatusbar() { Status++; }
    void OnMediaChange(PCIDLIST_ABSOLUTE Drive);
};

struct CabinetTab { PCIDLIST_ABSOLUTE Pidl; int Titles; };

struct CCabinetWindow
{
    CabinetTab m_Tabs[4];
    int m_TabCount, m_ActiveTab, Addresses, Syncs;
    CabinetTab *ActiveTab() { return &m_Tabs[m_ActiveTab]; }
    void UpdateTitle(CabinetTab *Tab) { Tab->Titles++; }
    void UpdateAddress() { Addresses++; }
    void SyncTabs() { Syncs++; }
    void RenameMediaTabs(PCIDLIST_ABSOLUTE drive);
};

#include "view_media.h"
#include "frame_media.h"

static void View(PCIDLIST_ABSOLUTE Folder, PCIDLIST_ABSOLUTE Drive, BOOL Reads)
{
    CDefView Window = { Folder };

    Window.OnMediaChange(Drive);
    HOST_CHECK_MSG(Window.Refreshes == (Reads ? 1 : 0) && Window.Status == Window.Refreshes, "%s: read %d times", Folder, Window.Refreshes);
    HOST_CHECK_MSG(Window.Repaints == (Reads ? 0 : 1), "%s: repainted %d times", Folder, Window.Repaints);
}

int main(void)
{
    View("PC/D:", "PC/D:", TRUE);
    View("PC/D:/folder", "PC/D:", TRUE);
    /* This PC only shows another name and icon; other drives keep their files */
    View("PC", "PC/D:", FALSE);
    View("PC/C:", "PC/D:", FALSE);
    View("PC/C:", NULL, FALSE);

    CCabinetWindow Frame = { { { "PC/C:" }, { "PC/D:" }, { "PC/D:/folder" }, { NULL } }, 4, 1 };
    Frame.RenameMediaTabs("PC/D:");
    HOST_CHECK(Frame.m_Tabs[0].Titles == 0 && Frame.m_Tabs[1].Titles == 1 && Frame.m_Tabs[2].Titles == 1 && Frame.m_Tabs[3].Titles == 0);
    HOST_CHECK(Frame.Addresses == 1 && Frame.Syncs == 1);

    /* The address bar belongs to the tab in front */
    Frame.m_ActiveTab = 0;
    Frame.RenameMediaTabs("PC/D:");
    HOST_CHECK(Frame.Addresses == 1 && Frame.Syncs == 2);
    Frame.RenameMediaTabs("PC/E:");
    HOST_CHECK(Frame.Addresses == 1 && Frame.Syncs == 2);
    return HOST_CHECK_DONE();
}
