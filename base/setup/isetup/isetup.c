/*
 * PROJECT:     LiberNT setup launcher for 32-bit installers with a 16-bit launcher
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Run the 32-bit setup engine of an installer whose own launcher is a 16-bit program
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

/*
 * CreateProcess starts this program in place of the 16-bit launcher, as set under
 * HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion\NtVdm64, with the command line
 *     setup.exe -isw64"<the 16-bit launcher>" <its arguments>
 * The engine and its DLLs are packed in an archive next to the launcher.
 */

#include <stdarg.h>
#include <windef.h>
#include <winbase.h>
#include <winnls.h>
#include <winuser.h>
#include <strsafe.h>
#include "isetup.h"

#define MODULE_SWITCH L"-isw64"
#define ENGINE_ARCHIVE L"_INST32I.EX_"
#define ENGINE_ROLE "INSTALL.EXE"
#define BOOT16_ROLE "BOOT16.EXE"
#define MAX_ARCHIVE_SIZE (16 * 1024 * 1024)
#define MAX_COMMAND_LINE 4096

static WCHAR SourceDir[MAX_PATH];   /* Ends with a backslash */
static WCHAR TempDir[MAX_PATH];
static WCHAR EnginePath[MAX_PATH];

static BOOL
JoinPath(PWSTR Path, PCWSTR Folder, PCWSTR Name)
{
    SIZE_T Length = wcslen(Folder);
    PCWSTR Separator = Length && Folder[Length - 1] == L'\\' ? L"" : L"\\";

    if (SUCCEEDED(StringCchPrintfW(Path, MAX_PATH, L"%s%s%s", Folder, Separator, Name)))
        return TRUE;
    SetLastError(ERROR_FILENAME_EXCED_RANGE);
    return FALSE;
}

/* Takes the path of the 16-bit launcher off the command line and returns the arguments that follow it */
static PCWSTR
ParseCommandLine(PCWSTR Arguments)
{
    PCWSTR End;
    PWSTR Name;

    while (*Arguments == L' ' || *Arguments == L'\t')
        Arguments++;
    if (_wcsnicmp(Arguments, MODULE_SWITCH, ARRAYSIZE(MODULE_SWITCH) - 1))
        return NULL;
    Arguments += ARRAYSIZE(MODULE_SWITCH) - 1;

    if (*Arguments == L'"')
    {
        End = wcschr(++Arguments, L'"');
        if (!End)
            return NULL;
    }
    else
    {
        End = Arguments + wcscspn(Arguments, L" \t");
    }

    if (End == Arguments || FAILED(StringCchCopyNW(SourceDir, ARRAYSIZE(SourceDir), Arguments, End - Arguments)))
        return NULL;
    Name = wcsrchr(SourceDir, L'\\');
    if (!Name)
        return NULL;
    Name[1] = UNICODE_NULL;

    if (*End == L'"')
        End++;
    while (*End == L' ' || *End == L'\t')
        End++;
    return End;
}

static PBYTE
ReadArchive(PDWORD Size)
{
    WCHAR Path[MAX_PATH];
    LARGE_INTEGER FileSize;
    PBYTE Data = NULL;
    HANDLE File;

    if (!JoinPath(Path, SourceDir, ENGINE_ARCHIVE))
        return NULL;
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return NULL;

    if (GetFileSizeEx(File, &FileSize))
    {
        if (FileSize.QuadPart > MAX_ARCHIVE_SIZE)
            SetLastError(ERROR_BAD_FORMAT);
        else if (!(Data = HeapAlloc(GetProcessHeap(), 0, FileSize.LowPart + 1)))
            SetLastError(ERROR_NOT_ENOUGH_MEMORY);
    }
    if (Data && (!ReadFile(File, Data, FileSize.LowPart, Size, NULL) || *Size != FileSize.LowPart))
    {
        DWORD Error = GetLastError();

        HeapFree(GetProcessHeap(), 0, Data);
        Data = NULL;
        SetLastError(Error);
    }
    CloseHandle(File);
    return Data;
}

/* The engine expects to run from a folder with such a name */
static BOOL
CreateTempFolder(VOID)
{
    WCHAR Temp[MAX_PATH], Name[32];
    DWORD Length;
    UINT i;

    Length = GetTempPathW(ARRAYSIZE(Temp), Temp);
    if (!Length || Length >= ARRAYSIZE(Temp))
        return FALSE;
    /* The engine takes its folder from an argument without quotes */
    Length = GetShortPathNameW(Temp, Temp, ARRAYSIZE(Temp));
    if (!Length || Length >= ARRAYSIZE(Temp))
        return FALSE;

    for (i = 1; i < 1000; i++)
    {
        StringCchPrintfW(Name, ARRAYSIZE(Name), L"_ISTMP%u.DIR", i);
        if (!JoinPath(TempDir, Temp, Name))
            break;
        if (CreateDirectoryW(TempDir, NULL))
            return TRUE;
        if (GetLastError() != ERROR_ALREADY_EXISTS)
            break;
    }
    TempDir[0] = UNICODE_NULL;
    return FALSE;
}

static BOOL
UnpackFile(const IS_ARCHIVE_FILE *Packed)
{
    WCHAR Name[IS_NAME_LENGTH], Path[MAX_PATH];
    BOOL Result = FALSE;
    DWORD Written;
    HANDLE File;
    PBYTE Data;

    if (Packed->Size > MAX_ARCHIVE_SIZE)
    {
        SetLastError(ERROR_BAD_FORMAT);
        return FALSE;
    }
    if (!MultiByteToWideChar(CP_ACP, 0, Packed->Name, -1, Name, ARRAYSIZE(Name)) || !JoinPath(Path, TempDir, Name))
        return FALSE;
    if (!strcmp(Packed->Role, ENGINE_ROLE))
        StringCchCopyW(EnginePath, ARRAYSIZE(EnginePath), Path);

    Data = HeapAlloc(GetProcessHeap(), 0, Packed->Size + 1);
    if (!Data)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    if (!IsExplode(Packed->Data, Packed->PackedSize, Data, Packed->Size))
    {
        SetLastError(ERROR_BAD_FORMAT);
    }
    else
    {
        File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        if (File != INVALID_HANDLE_VALUE)
        {
            Result = WriteFile(File, Data, Packed->Size, &Written, NULL) && Written == Packed->Size;
            CloseHandle(File);
        }
    }
    HeapFree(GetProcessHeap(), 0, Data);
    return Result;
}

static BOOL
UnpackEngine(VOID)
{
    IS_ARCHIVE_FILE File;
    BOOL Result = TRUE;
    DWORD Size = 0;
    PBYTE Archive;
    UINT i;

    Archive = ReadArchive(&Size);
    if (!Archive)
        return FALSE;
    if (!CreateTempFolder())
    {
        DWORD Error = GetLastError();

        HeapFree(GetProcessHeap(), 0, Archive);
        SetLastError(Error);
        return FALSE;
    }

    for (i = 0; Result && IsArchiveGetFile(Archive, Size, i, &File); i++)
    {
        /* The helper that calls 16-bit DLLs cannot run either */
        if (strcmp(File.Role, BOOT16_ROLE))
            Result = UnpackFile(&File);
    }
    if (Result && !EnginePath[0])
    {
        SetLastError(ERROR_BAD_FORMAT);
        Result = FALSE;
    }
    HeapFree(GetProcessHeap(), 0, Archive);
    return Result;
}

/* The language of the user if the installer has it, else its default. Returns FALSE without a list of languages. */
static BOOL
GetSetupLanguage(PWSTR Language, DWORD Size)
{
    WCHAR Path[MAX_PATH], Key[16], Value[16];
    LANGID User = GetUserDefaultUILanguage();
    UINT Count, i;

    if (!JoinPath(Path, SourceDir, L"setup.lid"))
        return FALSE;
    Count = GetPrivateProfileIntW(L"Languages", L"count", 0, Path);
    for (i = 0; i < Count && i < 256; i++)
    {
        StringCchPrintfW(Key, ARRAYSIZE(Key), L"key%u", i);
        GetPrivateProfileStringW(L"Languages", Key, L"", Value, ARRAYSIZE(Value), Path);
        if (Value[0] && PRIMARYLANGID(wcstoul(Value, NULL, 16)) == PRIMARYLANGID(User))
            return SUCCEEDED(StringCchPrintfW(Language, Size, L"%04lx", wcstoul(Value, NULL, 16)));
    }

    GetPrivateProfileStringW(L"Languages", L"Default", L"", Value, ARRAYSIZE(Value), Path);
    return Value[0] && SUCCEEDED(StringCchPrintfW(Language, Size, L"%04lx", wcstoul(Value, NULL, 16)));
}

/*
 * What the original 32-bit launcher passes to the engine:
 *     <arguments> -f<script> -z1 -cx -x<folder of the engine> -x1"<source folder>" -q1<language>
 */
static BOOL
BuildEngineCommandLine(PWSTR CommandLine, SIZE_T Size, PCWSTR Arguments)
{
    WCHAR ShortSource[MAX_PATH], Script[MAX_PATH], SetupIni[MAX_PATH], IniArguments[512], Language[16];
    DWORD Length;

    /* The path of the script has no quotes, so it must not have spaces */
    Length = GetShortPathNameW(SourceDir, ShortSource, ARRAYSIZE(ShortSource));
    if (!Length || Length >= ARRAYSIZE(ShortSource))
        StringCchCopyW(ShortSource, ARRAYSIZE(ShortSource), SourceDir);
    if (!JoinPath(Script, ShortSource, L"SETUP.INS") || !JoinPath(SetupIni, SourceDir, L"SETUP.INI"))
        return FALSE;
    GetPrivateProfileStringW(L"Startup", L"CmdLine", L"", IniArguments, ARRAYSIZE(IniArguments), SetupIni);

    if (FAILED(StringCchPrintfW(CommandLine, Size, L"%s %s %s -f%s -z1 -cx -x%s -x1\"%s\"", EnginePath, Arguments,
                                IniArguments, Script, TempDir, SourceDir)) ||
        (GetSetupLanguage(Language, ARRAYSIZE(Language)) &&
         (FAILED(StringCchCatW(CommandLine, Size, L" -q1")) || FAILED(StringCchCatW(CommandLine, Size, Language)))))
    {
        SetLastError(ERROR_FILENAME_EXCED_RANGE);
        return FALSE;
    }
    return TRUE;
}

static BOOL
RunEngine(PCWSTR Arguments, PDWORD ExitCode)
{
    WCHAR CommandLine[MAX_COMMAND_LINE];
    PROCESS_INFORMATION Process;
    STARTUPINFOW Startup;
    MSG Message;

    if (!BuildEngineCommandLine(CommandLine, ARRAYSIZE(CommandLine), Arguments))
        return FALSE;

    GetStartupInfoW(&Startup);
    if (!CreateProcessW(EnginePath, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
        return FALSE;
    CloseHandle(Process.hThread);

    /* The caller may wait for this program, so stay until the engine is done */
    while (MsgWaitForMultipleObjects(1, &Process.hProcess, FALSE, INFINITE, QS_ALLINPUT) == WAIT_OBJECT_0 + 1)
    {
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
    GetExitCodeProcess(Process.hProcess, ExitCode);
    CloseHandle(Process.hProcess);
    return TRUE;
}

static VOID
DeleteFolder(PCWSTR Folder)
{
    WCHAR Path[MAX_PATH];
    WIN32_FIND_DATAW Data;
    HANDLE Find;

    if (!JoinPath(Path, Folder, L"*"))
        return;
    Find = FindFirstFileW(Path, &Data);
    if (Find != INVALID_HANDLE_VALUE)
    {
        do
        {
            if (!wcscmp(Data.cFileName, L".") || !wcscmp(Data.cFileName, L"..") ||
                !JoinPath(Path, Folder, Data.cFileName))
            {
                continue;
            }
            if (!(Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
            {
                SetFileAttributesW(Path, FILE_ATTRIBUTE_NORMAL);
                DeleteFileW(Path);
            }
            else if (Data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)
            {
                RemoveDirectoryW(Path);
            }
            else
            {
                DeleteFolder(Path);
            }
        } while (FindNextFileW(Find, &Data));
        FindClose(Find);
    }
    RemoveDirectoryW(Folder);
}

static VOID
ShowError(DWORD Error)
{
    WCHAR SetupIni[MAX_PATH], Title[128] = L"";
    PWSTR Text = NULL;

    if (JoinPath(SetupIni, SourceDir, L"SETUP.INI"))
        GetPrivateProfileStringW(L"Startup", L"AppName", L"", Title, ARRAYSIZE(Title), SetupIni);
    if (FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                       NULL, Error, 0, (PWSTR)&Text, 0, NULL))
    {
        MessageBoxW(NULL, Text, Title[0] ? Title : L"InstallShield", MB_OK | MB_ICONERROR);
        LocalFree(Text);
    }
}

int WINAPI
wWinMain(HINSTANCE Instance, HINSTANCE Previous, PWSTR CommandLine, int Show)
{
    PCWSTR Arguments = ParseCommandLine(CommandLine);
    DWORD Error = ERROR_SUCCESS, ExitCode = 1;

    if (!Arguments)
        Error = ERROR_BAD_ARGUMENTS;
    else if (!UnpackEngine() || !RunEngine(Arguments, &ExitCode))
        Error = GetLastError();

    if (TempDir[0])
        DeleteFolder(TempDir);
    if (Error)
        ShowError(Error);
    return ExitCode;
}
