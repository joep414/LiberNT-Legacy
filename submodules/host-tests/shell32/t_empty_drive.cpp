/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The name of a drive in This PC, and what its window says when it has no items
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <string.h>
#include <wctype.h>
#include <hostcheck.h>
#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winerror.h>
#include <winuser.h>

#define EMPTY_FOLDER L"empty"
#define NOT_READY L"not ready"
#define IDS_FOLDER_EMPTY 7

static HINSTANCE shell32_hInstance;
static int Reads;

static bool IsFloppyDrive(PCWSTR Path) { return Path[0] == L'A'; }
static HRESULT getLabelForDriveFromAutoRun(PCWSTR, PWSTR, UINT) { return E_FAIL; }

static HRESULT GetRawDriveLabel(PCWSTR, PWSTR Label, UINT)
{
    Reads++;
    wcscpy(Label, L"DISK");
    return S_OK;
}

static int WINAPI TestLoadString(HINSTANCE, UINT Id, PWSTR Text, int Size)
{
    HOST_CHECK(Id == IDS_FOLDER_EMPTY && Size == 64);
    wcscpy(Text, EMPTY_FOLDER);
    return 5;
}

static DWORD WINAPI TestFormatMessage(DWORD Flags, LPCVOID Source, DWORD Id, DWORD, PWSTR Text, DWORD Size, va_list *)
{
    HOST_CHECK((Flags & FORMAT_MESSAGE_FROM_SYSTEM) && (Flags & FORMAT_MESSAGE_IGNORE_INSERTS));
    HOST_CHECK(!(Flags & FORMAT_MESSAGE_ALLOCATE_BUFFER) && !Source && Size == 64);
    if (Id != ERROR_NOT_READY)
        return 0;
    wcscpy(Text, NOT_READY);
    return 9;
}

#define LoadStringW TestLoadString
#define FormatMessageW TestFormatMessage

struct CDefView
{
    HRESULT m_FillResult;
    BOOL GetEmptyMessage(PWSTR Message, INT Size);
};

#include "drive_label.h"
#include "empty_message.h"

static BOOL Says(HRESULT Result, PCWSTR Want)
{
    CDefView View = { Result };
    WCHAR Text[64] = L"";

    return View.GetEmptyMessage(Text, 64) && !wcscmp(Text, Want);
}

int main(void)
{
    WCHAR Label[32] = L"";

    HOST_CHECK(GetDriveLabel(L"C:\\", Label, 32, FALSE) == S_OK && !wcscmp(Label, L"DISK") && Reads == 1);

    /* This PC names a floppy drive without a look at the disk; only a rename needs the label */
    Reads = 0;
    Label[0] = 0;
    HOST_CHECK(GetDriveLabel(L"A:\\", Label, 32, FALSE) != S_OK && !Label[0]);
    HOST_CHECK_MSG(Reads == 0, "A: was read");
    HOST_CHECK(GetDriveLabel(L"A:\\", Label, 32, TRUE) == S_OK && !wcscmp(Label, L"DISK") && Reads == 1);

    HOST_CHECK(Says(S_OK, EMPTY_FOLDER));
    HOST_CHECK(Says(S_FALSE, EMPTY_FOLDER));
    HOST_CHECK_MSG(Says(HRESULT_FROM_WIN32(ERROR_NOT_READY), NOT_READY), "a drive without a disk is called empty");
    HOST_CHECK(Says(E_FAIL, EMPTY_FOLDER));
    return HOST_CHECK_DONE();
}
