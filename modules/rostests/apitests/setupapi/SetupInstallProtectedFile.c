/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that an application's setup leaves a protected system file alone, now and at the next restart
 */

#include <apitest.h>
#include <winuser.h>
#include <winreg.h>
#include <setupapi.h>
#include <sddl.h>
#include <aclapi.h>
#include <strsafe.h>

/* The directory lets administrators add files but not delete those of others, like system32 */
#define DIRECTORY_SDDL L"D:P(A;;0x1301bf;;;SY)(A;OICIIO;GA;;;SY)(A;;0x1301bf;;;BA)(A;OICIIO;GA;;;BA)"
#define OPEN_SDDL L"D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)"
#define PROTECTED_SDDL \
    L"O:S-1-5-80-956008885-3418522649-1831038044-1853292631-2271478464" \
    L"D:P(A;;FA;;;S-1-5-80-956008885-3418522649-1831038044-1853292631-2271478464)(A;;0x1200a9;;;BA)(A;;0x1200a9;;;SY)"
/* The INF files also let SYSTEM write, so SfcIsFileProtected does not report them */
#define INF_SDDL \
    L"O:S-1-5-80-956008885-3418522649-1831038044-1853292631-2271478464" \
    L"D:P(A;;FA;;;S-1-5-80-956008885-3418522649-1831038044-1853292631-2271478464)(A;;0x1200a9;;;BA)(A;;FA;;;SY)"

static BOOL
WriteTestFile(PCWSTR Path, const char *Text)
{
    DWORD Written = 0;
    HANDLE File;
    BOOL Result;

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Result = WriteFile(File, Text, (DWORD)strlen(Text), &Written, NULL) && Written == strlen(Text);
    CloseHandle(File);
    return Result;
}

static void
CheckContent(PCWSTR Path, const char *Expected)
{
    char Data[16] = "";
    DWORD Read = 0;
    HANDLE File;

    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Cannot open %ls: %lu\n", Path, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    ok(ReadFile(File, Data, sizeof(Data) - 1, &Read, NULL), "Cannot read %ls: %lu\n", Path, GetLastError());
    ok(!strcmp(Data, Expected), "%ls holds '%s', expected '%s'\n", Path, Data, Expected);
    CloseHandle(File);
}

static BOOL
SetSecurity(PCWSTR Path, PCWSTR Sddl)
{
    PSECURITY_DESCRIPTOR Descriptor;
    SECURITY_INFORMATION Information = DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION;
    BOOL Present, Defaulted;
    PSID Owner = NULL;
    PACL Dacl = NULL;
    DWORD Error;

    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(Sddl, SDDL_REVISION_1, &Descriptor, NULL))
        return FALSE;
    GetSecurityDescriptorOwner(Descriptor, &Owner, &Defaulted);
    GetSecurityDescriptorDacl(Descriptor, &Present, &Dacl, &Defaulted);
    if (Owner)
        Information |= OWNER_SECURITY_INFORMATION;
    Error = SetNamedSecurityInfoW((PWSTR)Path, SE_FILE_OBJECT, Information, Owner, NULL, Dacl, NULL);
    LocalFree(Descriptor);
    SetLastError(Error);
    return Error == ERROR_SUCCESS;
}

static BOOL
EnableRestorePrivilege(void)
{
    TOKEN_PRIVILEGES Privileges = { 1 };
    HANDLE Token;
    BOOL Result;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES, &Token))
        return FALSE;
    Privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    Result = LookupPrivilegeValueW(NULL, L"SeRestorePrivilege", &Privileges.Privileges[0].Luid) &&
             AdjustTokenPrivileges(Token, FALSE, &Privileges, 0, NULL, NULL) && GetLastError() == ERROR_SUCCESS;
    CloseHandle(Token);
    return Result;
}

static UINT CALLBACK
CountDelayed(PVOID Context, UINT Notification, UINT_PTR Param1, UINT_PTR Param2)
{
    if (Notification == SPFILENOTIFY_FILEOPDELAYED)
        ++*(ULONG *)Context;
    if (Notification == SPFILENOTIFY_COPYERROR)
    {
        ok(0, "Copy error %u\n", ((const FILEPATHS_W *)Param1)->Win32Error);
        return FILEOP_SKIP;
    }
    return FILEOP_DOIT;
}

START_TEST(SetupInstallProtectedFile)
{
    static const DWORD Styles[] = { 0, SP_COPY_NEWER, SP_COPY_IN_USE_NEEDS_REBOOT, SP_COPY_FORCE_IN_USE };
    WCHAR Temp[MAX_PATH], Root[MAX_PATH], Target[MAX_PATH], Inf[MAX_PATH], Source[MAX_PATH], Free[MAX_PATH];
    ULONG Delayed, Index;
    HSPFILEQ Queue;
    BOOL Result;

    GetTempPathW(ARRAYSIZE(Temp), Temp);
    StringCchPrintfW(Source, ARRAYSIZE(Source), L"%slntprotsrc.bin", Temp);
    StringCchPrintfW(Root, ARRAYSIZE(Root), L"%slntprotected", Temp);
    StringCchPrintfW(Target, ARRAYSIZE(Target), L"%s\\protected.bin", Root);
    StringCchPrintfW(Inf, ARRAYSIZE(Inf), L"%s\\inf.bin", Root);
    StringCchPrintfW(Free, ARRAYSIZE(Free), L"%s\\free.bin", Root);
    CreateDirectoryW(Root, NULL);

    if (!EnableRestorePrivilege() || !WriteTestFile(Source, "new") || !WriteTestFile(Target, "old") ||
        !WriteTestFile(Inf, "old") || !SetSecurity(Target, PROTECTED_SDDL) || !SetSecurity(Inf, INF_SDDL) ||
        !SetSecurity(Root, DIRECTORY_SDDL))
    {
        skip("Cannot set up a protected file: %lu\n", GetLastError());
        goto Cleanup;
    }

    for (Index = 0; Index < ARRAYSIZE(Styles); Index++)
    {
        Delayed = 0;
        Result = SetupInstallFileW(NULL, NULL, Source, NULL, Target, SP_COPY_SOURCE_ABSOLUTE | Styles[Index],
                                   CountDelayed, &Delayed);
        ok(Result, "style 0x%lx: failed with %lu\n", Styles[Index], GetLastError());
        ok(Delayed == 0, "style 0x%lx: the copy was queued for the next restart\n", Styles[Index]);
        CheckContent(Target, "old");

        Delayed = 0;
        Result = SetupInstallFileW(NULL, NULL, Source, NULL, Inf, SP_COPY_SOURCE_ABSOLUTE | Styles[Index],
                                   CountDelayed, &Delayed);
        ok(Result, "style 0x%lx: INF failed with %lu\n", Styles[Index], GetLastError());
        ok(Delayed == 0, "style 0x%lx: the INF copy was queued for the next restart\n", Styles[Index]);
        CheckContent(Inf, "old");
    }

    /* The queue goes on to the files that are not protected */
    Queue = SetupOpenFileQueue();
    ok(Queue != INVALID_HANDLE_VALUE, "SetupOpenFileQueue failed: %lu\n", GetLastError());
    if (Queue != INVALID_HANDLE_VALUE)
    {
        Delayed = 0;
        Temp[lstrlenW(Temp) - 1] = UNICODE_NULL;
        ok(SetupQueueCopyW(Queue, Temp, NULL, L"lntprotsrc.bin", NULL, NULL, Root, L"protected.bin", 0),
           "SetupQueueCopyW failed: %lu\n", GetLastError());
        ok(SetupQueueCopyW(Queue, Temp, NULL, L"lntprotsrc.bin", NULL, NULL, Root, L"free.bin", 0),
           "SetupQueueCopyW failed: %lu\n", GetLastError());
        ok(SetupCommitFileQueueW(NULL, Queue, CountDelayed, &Delayed), "Commit failed: %lu\n", GetLastError());
        ok(Delayed == 0, "%lu copies were queued for the next restart\n", Delayed);
        CheckContent(Target, "old");
        CheckContent(Free, "new");
        SetupCloseFileQueue(Queue);
    }

Cleanup:
    SetSecurity(Root, OPEN_SDDL);
    DeleteFileW(Free);
    DeleteFileW(Target);
    DeleteFileW(Inf);
    DeleteFileW(Source);
    ok(RemoveDirectoryW(Root), "Files were left in %ls: %lu\n", Root, GetLastError());
}
