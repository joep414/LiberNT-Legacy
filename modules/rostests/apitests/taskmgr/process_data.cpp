/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Task Manager architecture names, account name and program detail reuse
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "app.h"
#include "process_arch.h"
#include "process_cache.h"
#include <apitest.h>
#undef S

static int Lookups;

static BOOL
CountLookup(PSID Sid, BOOL Full, WCHAR *Buffer, int Count)
{
    Lookups++;
    if (*GetSidSubAuthority(Sid, 0) == SECURITY_NETWORK_SERVICE_RID)
        return FALSE;
    StringCchPrintfW(Buffer, Count, L"%d-%lu", Full, *GetSidSubAuthority(Sid, 0));
    return TRUE;
}

static void
CheckName(Vec<SidName> &Cache, WELL_KNOWN_SID_TYPE Type, BOOL Full, const WCHAR *Expected, int ExpectedLookups)
{
    BYTE Sid[SECURITY_MAX_SID_SIZE];
    DWORD Size = sizeof(Sid);
    WCHAR Name[96] = L"";
    BOOL Found;

    ok(CreateWellKnownSid(Type, NULL, Sid, &Size), "no SID %d, error %lu\n", Type, GetLastError());
    Lookups = 0;
    Found = TmCachedSidName(Cache, Sid, Full, Name, _countof(Name), CountLookup);
    ok(Found == (Expected != NULL), "SID %d: found %d\n", Type, Found);
    ok(!lstrcmpW(Name, Expected ? Expected : L""), "SID %d: name %s\n", Type, wine_dbgstr_w(Name));
    ok(Lookups == ExpectedLookups, "SID %d: %d lookups instead of %d\n", Type, Lookups, ExpectedLookups);
}

START_TEST(process_data)
{
    static const struct { USHORT Machine; const WCHAR *Name; } Machines[] =
    {
        { IMAGE_FILE_MACHINE_I386, L"x86" },
        { IMAGE_FILE_MACHINE_AMD64, L"x64" },
        { IMAGE_FILE_MACHINE_ARM64EC, L"x64" },
        { IMAGE_FILE_MACHINE_ARM64, L"ARM64" },
        { IMAGE_FILE_MACHINE_RISCV64, L"RISCV64" },
        { IMAGE_FILE_MACHINE_UNKNOWN, L"" }
    };
    static const struct { const WCHAR *Image, *CommandLine, *Program; } Programs[] =
    {
        { L"C:\\Windows\\system32\\ntvdm.exe", L"\"C:\\Windows\\system32\\ntvdm.exe\" -a \"C:\\Old games\\a.exe\" b \"c\"",
          L"C:\\Old games\\a.exe" },
        { L"c:\\windows\\SYSTEM32\\NTVDM.EXE", L"\"x\" -a \"d:\\setup.exe\" ", L"d:\\setup.exe" },
        { L"C:\\Windows\\system32\\ntvdm.exe", L"ntvdm.exe", NULL },
        { L"C:\\Windows\\system32\\ntvdm.exe", L"\"ntvdm.exe\" -a \"unfinished", NULL },
        { L"C:\\Windows\\system32\\ntvdm.exe", L"\"ntvdm.exe\" -a \"\"", NULL },
        { L"C:\\Windows\\system32\\notntvdm.exe", L"\"x\" -a \"d:\\setup.exe\"", NULL },
        { L"C:\\Windows\\notepad.exe", L"\"x\" -a \"d:\\setup.exe\"", NULL }
    };
    WCHAR Program[MAX_PATH];
    Vec<SidName> Cache;
    Vec<ProcExtra *> Extras;
    ProcExtra Known, Pending, Wanted;

    for (UINT i = 0; i < _countof(Machines); i++)
    {
        ok(!lstrcmpW(TmMachineName(Machines[i].Machine), Machines[i].Name), "machine %#x: %s\n",
           Machines[i].Machine, wine_dbgstr_w(TmMachineName(Machines[i].Machine)));
    }

    for (UINT i = 0; i < _countof(Programs); i++)
    {
        BOOL Found = TmWin16Program(Programs[i].Image, Programs[i].CommandLine, Program, _countof(Program));
        ok(Found == (Programs[i].Program != NULL), "command line %u: found %d\n", i, Found);
        if (Found && Programs[i].Program)
            ok(!lstrcmpW(Program, Programs[i].Program), "command line %u: %s\n", i, wine_dbgstr_w(Program));
    }
    ok(!TmWin16Program(Programs[0].Image, Programs[0].CommandLine, Program, 5), "a path was cut\n");

    CheckName(Cache, WinLocalSystemSid, FALSE, L"0-18", 1);
    CheckName(Cache, WinLocalSystemSid, FALSE, L"0-18", 0);
    CheckName(Cache, WinLocalSystemSid, TRUE, L"1-18", 1);
    CheckName(Cache, WinLocalServiceSid, FALSE, L"0-19", 1);
    CheckName(Cache, WinLocalSystemSid, TRUE, L"1-18", 0);
    CheckName(Cache, WinNetworkServiceSid, FALSE, NULL, 1);
    CheckName(Cache, WinNetworkServiceSid, FALSE, NULL, 1);

    ZeroMemory(&Known, sizeof(Known));
    ZeroMemory(&Pending, sizeof(Pending));
    ZeroMemory(&Wanted, sizeof(Wanted));
    StringCchCopyW(Known.path, _countof(Known.path), L"C:\\Windows\\System32\\svchost.exe");
    StringCchCopyW(Pending.path, _countof(Pending.path), L"C:\\Windows\\explorer.exe");
    Known.resolved = Wanted.resolved = TRUE;
    Extras.Push(&Pending);
    Extras.Push(&Wanted);
    Extras.Push(&Known);
    StringCchCopyW(Wanted.path, _countof(Wanted.path), L"c:\\windows\\system32\\SVCHOST.EXE");
    ok(TmFindResolvedImage(Extras, &Wanted) == &Known, "the resolved program is not reused\n");
    StringCchCopyW(Wanted.path, _countof(Wanted.path), L"C:\\Windows\\explorer.exe");
    ok(TmFindResolvedImage(Extras, &Wanted) == NULL, "a program without its details is reused\n");
}
