/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     CreateProcess runs the 32-bit program the NtVdm64 key lists for a 16-bit installer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <winver.h>

#define TEST_KEY L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\NtVdm64\\Setup16Test"
#define MAPPED_EXIT_CODE 0x516
#define POLICY_KEY L"SOFTWARE\\Policies\\Microsoft\\Windows\\AppCompat"

#define NE_OFFSET       0x40
#define RESOURCE_TABLE  0x40
#define VERSION_OFFSET  0x100

static BYTE Image[0x400];

static VOID PutWord(ULONG Offset, WORD Value)
{
    Image[Offset] = LOBYTE(Value);
    Image[Offset + 1] = HIBYTE(Value);
}

/* A block of a 16-bit version resource: length, length of the value, name, value, each part aligned to 4 bytes */
static ULONG PutBlock(ULONG Offset, PCSTR Name, const VOID *Value, WORD ValueLength)
{
    PutWord(Offset + 2, ValueLength);
    strcpy((char *)Image + Offset + 4, Name);
    Offset = (Offset + 4 + strlen(Name) + 1 + 3) & ~3;
    if (ValueLength)
        CopyMemory(Image + Offset, Value, ValueLength);
    return (Offset + ValueLength + 3) & ~3;
}

static ULONG PutString(ULONG Offset, PCSTR Name, PCSTR Value)
{
    ULONG End = PutBlock(Offset, Name, Value, strlen(Value) + 1);

    PutWord(Offset, End - Offset);
    return End;
}

/* The smallest 16-bit Windows program that has a version */
static BOOL CreateProgram(PCWSTR Path, PCSTR ProductVersion)
{
    static const WORD Translation[] = { 0x409, 1252 };
    VS_FIXEDFILEINFO Fixed = { VS_FFI_SIGNATURE, VS_FFI_STRUCVERSION };
    ULONG StringInfo, Table, VarInfo, Offset;
    DWORD Written;
    HANDLE File;
    BOOL Ret;

    ZeroMemory(Image, sizeof(Image));
    PutWord(0, IMAGE_DOS_SIGNATURE);
    PutWord(0x18, 0x40);
    PutWord(0x3C, NE_OFFSET);

    PutWord(NE_OFFSET, IMAGE_OS2_SIGNATURE);
    PutWord(NE_OFFSET + 0x24, RESOURCE_TABLE);          /* Resource table */
    PutWord(NE_OFFSET + 0x26, RESOURCE_TABLE + 0x20);   /* Resident names, the end of the resource table */
    Image[NE_OFFSET + 0x36] = 2;                        /* For Windows */

    /* Offsets in units of 16 bytes, one type with one resource */
    Offset = NE_OFFSET + RESOURCE_TABLE;
    PutWord(Offset, 4);
    PutWord(Offset + 2, 0x8010);
    PutWord(Offset + 4, 1);
    PutWord(Offset + 10, VERSION_OFFSET >> 4);
    PutWord(Offset + 12, (sizeof(Image) - VERSION_OFFSET) >> 4);
    PutWord(Offset + 16, 0x8001);

    StringInfo = PutBlock(VERSION_OFFSET, "VS_VERSION_INFO", &Fixed, sizeof(Fixed));
    Table = PutBlock(StringInfo, "StringFileInfo", NULL, 0);
    Offset = PutBlock(Table, "040904E4", NULL, 0);
    Offset = PutString(Offset, "ProductName", "Setup16 Test Product");
    Offset = PutString(Offset, "ProductVersion", ProductVersion);
    PutWord(Table, Offset - Table);
    PutWord(StringInfo, Offset - StringInfo);
    VarInfo = Offset;
    Offset = PutBlock(VarInfo, "VarFileInfo", NULL, 0);
    Table = Offset;
    Offset = PutBlock(Table, "Translation", Translation, sizeof(Translation));
    PutWord(Table, Offset - Table);
    PutWord(VarInfo, Offset - VarInfo);
    PutWord(VERSION_OFFSET, Offset - VERSION_OFFSET);

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Ret = WriteFile(File, Image, sizeof(Image), &Written, NULL) && Written == sizeof(Image);
    CloseHandle(File);
    return Ret;
}

static VOID SetString(HKEY Key, PCWSTR Name, PCWSTR Value)
{
    LONG Error = RegSetValueExW(Key, Name, 0, REG_SZ, (const BYTE *)Value, (wcslen(Value) + 1) * sizeof(WCHAR));

    ok(Error == ERROR_SUCCESS, "RegSetValueExW(%ls) returned %ld\n", Name, Error);
}

static BOOL Run(PCWSTR Application, PCWSTR CommandLine, PDWORD ExitCode)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    WCHAR Buffer[2 * MAX_PATH];

    if (CommandLine)
        wcscpy(Buffer, CommandLine);
    if (!CreateProcessW(Application, CommandLine ? Buffer : NULL, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
        return FALSE;
    WaitForSingleObject(Process.hProcess, INFINITE);
    GetExitCodeProcess(Process.hProcess, ExitCode);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    return TRUE;
}

START_TEST(CreateProcessSetup16)
{
    WCHAR Folder[MAX_PATH], Program[MAX_PATH], Self[MAX_PATH], CommandLine[2 * MAX_PATH];
    char **Arguments;
    DWORD ExitCode, OldValue, Value = 1, Size;
    int Count;
    HKEY Key, Policy;
    LONG Error, OldError;
    BOOL Ret;

    /* The replacement: <test> mapped "<16-bit program>" <its arguments> */
    Count = winetest_get_mainargs(&Arguments);
    if (Count >= 4 && !strcmp(Arguments[2], "mapped"))
    {
        PCSTR Name = strrchr(Arguments[3], '\\');

        if (!Name || _stricmp(Name, "\\Setup16 Test.exe"))
            ExitProcess(1);
        if (Count == 4)
            ExitProcess(MAPPED_EXIT_CODE);
        ExitProcess(Count == 6 && !strcmp(Arguments[4], "one") && !strcmp(Arguments[5], "two three") ?
                    MAPPED_EXIT_CODE + 1 : 2);
    }

    GetModuleFileNameW(NULL, Self, ARRAYSIZE(Self));
    GetTempPathW(ARRAYSIZE(Folder), Folder);
    _snwprintf(Program, ARRAYSIZE(Program), L"%lsSetup16 Test.exe", Folder);

    Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, TEST_KEY, 0, NULL, REG_OPTION_VOLATILE,
                            KEY_ALL_ACCESS | KEY_WOW64_64KEY, NULL, &Key, NULL);
    if (Error != ERROR_SUCCESS)
    {
        skip("Cannot create the key, error %ld\n", Error);
        return;
    }
    SetString(Key, L"InternalName", L"*");
    SetString(Key, L"ProductName", L"Setup16 Test*");
    SetString(Key, L"ProductVersion", L"5*");
    SetString(Key, L"MappedExeName", Self);
    SetString(Key, L"CommandLine", L"CreateProcessSetup16 mapped \"%m\" %c");

    ok(CreateProgram(Program, "5.10.0.0"), "Cannot create the program, error %lu\n", GetLastError());

    ExitCode = 0;
    _snwprintf(CommandLine, ARRAYSIZE(CommandLine), L"\"%ls\" one \"two three\"", Program);
    Ret = Run(NULL, CommandLine, &ExitCode);
    ok(Ret, "CreateProcessW failed with %lu\n", GetLastError());
    ok(ExitCode == MAPPED_EXIT_CODE + 1, "Exit code %lx\n", ExitCode);

    ExitCode = 0;
    Ret = Run(Program, CommandLine, &ExitCode);
    ok(Ret, "CreateProcessW failed with %lu\n", GetLastError());
    ok(ExitCode == MAPPED_EXIT_CODE + 1, "Exit code %lx\n", ExitCode);

    ExitCode = 0;
    Ret = Run(Program, NULL, &ExitCode);
    ok(Ret, "CreateProcessW failed with %lu\n", GetLastError());
    ok(ExitCode == MAPPED_EXIT_CODE, "Exit code %lx\n", ExitCode);

    /* The path has a space, and nothing marks where it ends */
    ExitCode = 0;
    _snwprintf(CommandLine, ARRAYSIZE(CommandLine), L"%ls one \"two three\"", Program);
    Ret = Run(NULL, CommandLine, &ExitCode);
    ok(Ret, "CreateProcessW failed with %lu\n", GetLastError());
    ok(ExitCode == MAPPED_EXIT_CODE + 1, "Exit code %lx\n", ExitCode);

    /* Another version is not the program the key lists */
    ok(CreateProgram(Program, "6.0"), "Cannot create the program, error %lu\n", GetLastError());
    Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, POLICY_KEY, 0, NULL, 0, KEY_ALL_ACCESS | KEY_WOW64_64KEY, NULL, &Policy, NULL);
    ok(Error == ERROR_SUCCESS, "Cannot open the policy key, error %ld\n", Error);
    Size = sizeof(OldValue);
    OldError = RegQueryValueExW(Policy, L"VDMDisallowed", NULL, NULL, (PBYTE)&OldValue, &Size);
    RegSetValueExW(Policy, L"VDMDisallowed", 0, REG_DWORD, (const BYTE *)&Value, sizeof(Value));
    ExitCode = 0;
    Ret = Run(Program, NULL, &ExitCode);
    ok(!Ret, "CreateProcessW ran a program that is not listed, exit code %lx\n", ExitCode);
    if (OldError == ERROR_SUCCESS)
        RegSetValueExW(Policy, L"VDMDisallowed", 0, REG_DWORD, (const BYTE *)&OldValue, sizeof(OldValue));
    else
        RegDeleteValueW(Policy, L"VDMDisallowed");
    RegCloseKey(Policy);

    DeleteFileW(Program);
    RegCloseKey(Key);
    Error = RegDeleteKeyExW(HKEY_LOCAL_MACHINE, TEST_KEY, KEY_WOW64_64KEY, 0);
    ok(Error == ERROR_SUCCESS, "RegDeleteKeyExW returned %ld\n", Error);
}
