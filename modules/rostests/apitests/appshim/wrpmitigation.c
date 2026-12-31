/*
 * PROJECT:     appshim_apitest
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Tests for the WRPMitigation shim
 * COPYRIGHT:   Copyright 2026 LiberNT Team
 */

#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include <strsafe.h>
#include "wine/test.h"

#include "appshim_apitest.h"

typedef BOOL (WINAPI *COPYFILEWPROC)(LPCWSTR, LPCWSTR, BOOL);
typedef BOOL (WINAPI *DELETEFILEWPROC)(LPCWSTR);
typedef BOOL (WINAPI *MOVEFILEWPROC)(LPCWSTR, LPCWSTR);
typedef BOOL (WINAPI *MOVEFILEEXWPROC)(LPCWSTR, LPCWSTR, DWORD);
typedef BOOL (WINAPI *SETFILEATTRIBUTESWPROC)(LPCWSTR, DWORD);
typedef HANDLE (WINAPI *CREATEFILEWPROC)(LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);

static PHOOKAPI Hooks;
static DWORD HookCount;
static WCHAR Protected[MAX_PATH], Source[MAX_PATH], Moved[MAX_PATH];
static DWORD ProtectedSize;

static PVOID FindHook(PCSTR Name)
{
    DWORD n;

    for (n = 0; n < HookCount; n++)
    {
        if (!lstrcmpA(Hooks[n].FunctionName, Name))
            return Hooks[n].ReplacementFunction;
    }
    ok(0, "%s is not hooked\n", Name);
    return NULL;
}

static DWORD SizeOf(PCWSTR FileName)
{
    WIN32_FILE_ATTRIBUTE_DATA Data;

    if (!GetFileAttributesExW(FileName, GetFileExInfoStandard, &Data))
        return INVALID_FILE_SIZE;
    return Data.nFileSizeLow;
}

static void WriteSource(void)
{
    DWORD Written;
    HANDLE File = CreateFileW(Source, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);

    ok(File != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    WriteFile(File, "new", 3, &Written, NULL);
    CloseHandle(File);
}

/* Windows leaves the error of the failed move behind in MoveFileExW */
#define ok_kept(Call) do { \
    BOOL Result; \
    WriteSource(); \
    SetLastError(0xdeadbeef); \
    Result = Call; \
    ok(Result, #Call ": error %lu\n", GetLastError()); \
    ok(GetLastError() == ERROR_SUCCESS || broken(GetLastError() == ERROR_ACCESS_DENIED), \
       #Call ": last error %lu\n", GetLastError()); \
    ok(SizeOf(Protected) == ProtectedSize, #Call " changed the file: size %lu\n", SizeOf(Protected)); \
    DeleteFileW(Moved); \
} while (0)

static void TestProtected(void)
{
    COPYFILEWPROC pCopyFileW = FindHook("CopyFileW");
    DELETEFILEWPROC pDeleteFileW = FindHook("DeleteFileW");
    MOVEFILEWPROC pMoveFileW = FindHook("MoveFileW");
    MOVEFILEEXWPROC pMoveFileExW = FindHook("MoveFileExW");
    SETFILEATTRIBUTESWPROC pSetFileAttributesW = FindHook("SetFileAttributesW");
    CREATEFILEWPROC pCreateFileW = FindHook("CreateFileW");
    WCHAR Missing[MAX_PATH], Path[MAX_PATH + 4];
    static const DWORD Dispositions[] = { CREATE_ALWAYS, OPEN_EXISTING, OPEN_ALWAYS, TRUNCATE_EXISTING };
    HANDLE File;
    DWORD n;

    if (!pCopyFileW || !pDeleteFileW || !pMoveFileW || !pMoveFileExW || !pSetFileAttributesW || !pCreateFileW)
        return;

    ok_kept(pCopyFileW(Source, Protected, FALSE));
    ok_kept(pMoveFileW(Source, Protected));
    ok_kept(pMoveFileExW(Source, Protected, MOVEFILE_REPLACE_EXISTING));
    ok_kept(pMoveFileW(Protected, Moved));
    ok_kept(pMoveFileExW(Protected, Moved, MOVEFILE_REPLACE_EXISTING));
    ok_kept(pMoveFileExW(Protected, NULL, MOVEFILE_DELAY_UNTIL_REBOOT));
    ok_kept(pDeleteFileW(Protected));
    ok_kept(pSetFileAttributesW(Protected, FILE_ATTRIBUTE_NORMAL));

    SetLastError(0xdeadbeef);
    ok(!pCopyFileW(Source, Protected, TRUE), "copied\n");
    ok(GetLastError() == ERROR_FILE_EXISTS, "error %lu\n", GetLastError());
    StringCchPrintfW(Missing, _countof(Missing), L"%s.missing", Source);
    SetLastError(0xdeadbeef);
    ok(!pCopyFileW(Missing, Protected, FALSE), "copied\n");
    ok(GetLastError() == ERROR_FILE_NOT_FOUND, "error %lu\n", GetLastError());

    for (n = 0; n < _countof(Dispositions); n++)
    {
        winetest_push_context("disposition %lu", Dispositions[n]);
        SetLastError(0xdeadbeef);
        File = pCreateFileW(Protected, GENERIC_READ | GENERIC_WRITE, 0, NULL, Dispositions[n], 0, NULL);
        ok(File != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
        ok(GetLastError() == ERROR_SUCCESS, "error %lu\n", GetLastError());
        ok(GetFileSize(File, NULL) == 0, "size %lu\n", GetFileSize(File, NULL));
        Path[0] = 0;
        GetFinalPathNameByHandleW(File, Path, _countof(Path), 0);
        CloseHandle(File);
        ok(Path[0] && GetFileAttributesW(Path) == INVALID_FILE_ATTRIBUTES, "%s is left\n", wine_dbgstr_w(Path));
        ok(SizeOf(Protected) == ProtectedSize, "size %lu\n", SizeOf(Protected));
        winetest_pop_context();
    }
    SetLastError(0xdeadbeef);
    File = pCreateFileW(Protected, GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL);
    ok(File == INVALID_HANDLE_VALUE, "created\n");
    ok(GetLastError() == ERROR_FILE_EXISTS, "error %lu\n", GetLastError());

    /* Reading is not affected */
    File = pCreateFileW(Protected, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    ok(GetFileSize(File, NULL) == ProtectedSize, "size %lu\n", GetFileSize(File, NULL));
    CloseHandle(File);

    /* Other files are handled as usual */
    WriteSource();
    ok(pMoveFileExW(Source, Moved, MOVEFILE_REPLACE_EXISTING), "error %lu\n", GetLastError());
    ok(SizeOf(Source) == INVALID_FILE_SIZE && SizeOf(Moved) == 3, "not moved\n");
    ok(pCopyFileW(Moved, Source, TRUE), "error %lu\n", GetLastError());
    ok(pDeleteFileW(Source) && pDeleteFileW(Moved), "error %lu\n", GetLastError());
    ok(SizeOf(Source) == INVALID_FILE_SIZE && SizeOf(Moved) == INVALID_FILE_SIZE, "not deleted\n");
}

START_TEST(wrpmitigation)
{
    tGETHOOKAPIS pGetHookAPIs = LoadShimDLL2(L"AcLayers.dll");
    WCHAR Temp[MAX_PATH];
    HANDLE File, Token;
    DWORD n;

    if (!pGetHookAPIs)
        return;
    Hooks = pGetHookAPIs("", L"WRPMitigation", &HookCount);
    ok(Hooks != NULL, "no hooks\n");
    if (!Hooks)
        return;
    for (n = 0; n < HookCount; n++)
    {
        Hooks[n].OriginalFunction = GetProcAddress(LoadLibraryA(Hooks[n].LibraryName), Hooks[n].FunctionName);
        ok(Hooks[n].OriginalFunction != NULL, "%s is missing\n", Hooks[n].FunctionName);
    }

    GetSystemDirectoryW(Protected, _countof(Protected));
    StringCchCatW(Protected, _countof(Protected), L"\\mfplay.dll");
    GetTempPathW(_countof(Temp), Temp);
    StringCchPrintfW(Source, _countof(Source), L"%swrp_source.tmp", Temp);
    StringCchPrintfW(Moved, _countof(Moved), L"%swrp_moved.tmp", Temp);
    DeleteFileW(Moved);
    ProtectedSize = SizeOf(Protected);

    /* Never touch a file that is not protected */
    File = CreateFileW(Protected, DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                       OPEN_EXISTING, 0, NULL);
    if (File != INVALID_HANDLE_VALUE || GetLastError() != ERROR_ACCESS_DENIED)
    {
        if (File != INVALID_HANDLE_VALUE)
            CloseHandle(File);
        skip("%s is not protected\n", wine_dbgstr_w(Protected));
        return;
    }
    TestProtected();

    /* Setup programs turn on this privilege, and could move the file with it */
    if (is_reactos() && OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES, &Token))
    {
        TOKEN_PRIVILEGES Privileges = { 1 };

        LookupPrivilegeValueW(NULL, L"SeRestorePrivilege", &Privileges.Privileges[0].Luid);
        Privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
        AdjustTokenPrivileges(Token, FALSE, &Privileges, 0, NULL, NULL);
        trace("restore privilege: %lu\n", GetLastError());
        CloseHandle(Token);
        TestProtected();
    }
    DeleteFileW(Source);
}
