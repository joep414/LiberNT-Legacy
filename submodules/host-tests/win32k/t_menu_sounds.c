/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Choosing a menu command and opening a menu ask for the sounds of those events
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <win32k.h>

_Check_return_ wint_t __cdecl towupper(_In_ wint_t c);
#include "subsystems/win/win32k/user/ntuser/menu.c"
#include <hostrt.h>

static ULONG Sound, Sounds, Commands;

VOID FASTCALL IntPlayEventSound(ULONG Event)
{
    Sound = Event;
    Sounds++;
}

BOOL FASTCALL UserPostMessage(HWND Wnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    HOST_CHECK(Msg == WM_COMMAND);
    Commands++;
    return TRUE;
}

PVOID NTAPI PsGetCurrentProcessWin32Process(VOID) { return NULL; }

static VOID Choose(const char *What, UINT Type, UINT State, UINT Flags, BOOL Runs)
{
    static WND Owner;
    MTRACKER Tracker = { .OwnerWnd = &Owner };
    ITEM Item = { .fType = Type, .fState = State, .wID = 7 };
    MENU Menu = { .cItems = 1, .iItem = 0, .rgItems = &Item };
    INT Id;

    Sounds = Commands = 0;
    Id = MENU_ExecFocusedItem(&Tracker, &Menu, Flags);
    HOST_CHECK_MSG(Id == (Runs ? 7 : -1) && Commands == (Runs && !(Flags & TPM_RETURNCMD)), "%s: returned %d", What, Id);
    HOST_CHECK_MSG(Sounds == Runs && (!Runs || Sound == EVENT_SOUND_MENUCOMMAND), "%s: asked for %u sounds", What,
                   (unsigned)Sounds);
}

int main(void)
{
    Choose("a command", 0, 0, 0, TRUE);
    Choose("a command the caller runs", 0, 0, TPM_RETURNCMD, TRUE);
    Choose("a disabled command", 0, MF_GRAYED, 0, FALSE);
    Choose("a separator", MF_SEPARATOR, 0, 0, FALSE);
    return HOST_CHECK_DONE();
}
