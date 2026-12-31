/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The program error sound starts before the message about the program that stopped working
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "eventsounds.h"

typedef struct { WCHAR ImagePath[MAX_PATH]; } WER_TARGET, *PWER_TARGET;
#define ARRAYSIZE _countof
#define IDS_STOPPED_WORKING 1
#define MB_YESNO 4
#define MB_ICONERROR 0x10
#define MB_DEFBUTTON2 0x100
#define MB_SETFOREGROUND 0x10000
#define MB_TOPMOST 0x40000
#define IDYES 6

static BOOL HaveText;
static int Boxes;

static void WerpDisplayName(PCWSTR Path, PWSTR Name, DWORD Size) { wcscpy(Name, Path); }
static HMODULE GetModuleHandleW(PCWSTR Name) { return NULL; }
static int LoadStringW(HMODULE Module, UINT Id, PWSTR Text, int Size) { wcscpy(Text, L"%s"); return HaveText; }
static HRESULT StringCchPrintfW(PWSTR Text, size_t Size, PCWSTR Format, ...) { Text[0] = 0; return 0; }

static int MessageBoxW(HWND Owner, PCWSTR Text, PCWSTR Title, UINT Type)
{
    Boxes++;
    HOST_CHECK_MSG(Plays == 1, "the message is up and %d sounds were played", Plays);
    return IDYES;
}

#include "crash.inc"

int main()
{
    WER_TARGET Target = { L"C:\\app.exe" };

    HOST_CHECK(!WerpPromptCrash(&Target, L"C:\\Dumps") && !Boxes);
    Expect("no message", L"");
    HaveText = TRUE;
    HOST_CHECK(WerpPromptCrash(&Target, L"C:\\Dumps") && Boxes == 1);
    Expect("message", L"AppGPFault");
    return HOST_CHECK_DONE();
}
