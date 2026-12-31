/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     File Explorer plays the navigation sound when a tab leaves the folder it shows
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <limits.h>
#include "eventsounds.h"

struct IExplorerBrowser { int Unused; };
struct CabinetTab
{
    IExplorerBrowser *Browser;
    void *Pidl;
    UINT NavigationPending;
};

class CCabinetWindow
{
public:
    CabinetTab m_Tabs[2];
    int m_TabCount;
    int Saved;

    void SaveViewState(CabinetTab *) { Saved++; }
    void OnNavigationPending(IExplorerBrowser *browser);
};

#include "navigation.inc"

int main()
{
    const DWORD Flags = SND_ALIAS | SND_APPLICATION | SND_ASYNC | SND_NODEFAULT;
    IExplorerBrowser First, Second, Other;
    CCabinetWindow Window = { { { &First, NULL, 0 }, { &Second, &Second, 0 } }, 2, 0 };

    Window.OnNavigationPending(&First);
    Expect("first folder of a new tab", L"");
    Window.OnNavigationPending(&Second);
    Expect("another folder", L"Navigating", Flags);
    Window.OnNavigationPending(&Other);
    Expect("another window", L"");
    HOST_CHECK(Window.m_Tabs[0].NavigationPending == 1 && Window.m_Tabs[1].NavigationPending == 1 && Window.Saved == 2);
    return HOST_CHECK_DONE();
}
