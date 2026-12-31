/*
 * PROJECT:     LiberNT 'Layers' Shim library
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Shim for setup programs that replace protected system files
 * COPYRIGHT:   Copyright 2026 LiberNT Team
 */

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winnls.h>
#include <shimlib.h>
#include "ntndk.h"

/*
 * Setup programs from before Windows Vista bring their own copies of system files, and stop when they cannot
 * install them. With the restore privilege, which they turn on to keep the permissions of a file, they can
 * even move a protected file away and put an old one in its place, which breaks everything that needs the
 * new one.
 *
 * This tells them that it worked, and leaves the protected file as it is. A program that opens a protected
 * file for writing gets an empty temporary file. Every other file is handled as usual.
 */

#define SHIM_NS         WRPMitigation
#include <setup_shim.inl>

typedef BOOL (WINAPI *COPYFILEAPROC)(LPCSTR, LPCSTR, BOOL);
typedef BOOL (WINAPI *COPYFILEWPROC)(LPCWSTR, LPCWSTR, BOOL);
typedef BOOL (WINAPI *COPYFILEEXAPROC)(LPCSTR, LPCSTR, LPPROGRESS_ROUTINE, LPVOID, LPBOOL, DWORD);
typedef BOOL (WINAPI *COPYFILEEXWPROC)(LPCWSTR, LPCWSTR, LPPROGRESS_ROUTINE, LPVOID, LPBOOL, DWORD);
typedef HANDLE (WINAPI *CREATEFILEAPROC)(LPCSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
typedef HANDLE (WINAPI *CREATEFILEWPROC)(LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
typedef BOOL (WINAPI *DELETEFILEAPROC)(LPCSTR);
typedef BOOL (WINAPI *DELETEFILEWPROC)(LPCWSTR);
typedef BOOL (WINAPI *MOVEFILEAPROC)(LPCSTR, LPCSTR);
typedef BOOL (WINAPI *MOVEFILEWPROC)(LPCWSTR, LPCWSTR);
typedef BOOL (WINAPI *MOVEFILEEXAPROC)(LPCSTR, LPCSTR, DWORD);
typedef BOOL (WINAPI *MOVEFILEEXWPROC)(LPCWSTR, LPCWSTR, DWORD);
typedef BOOL (WINAPI *SETFILEATTRIBUTESAPROC)(LPCSTR, DWORD);
typedef BOOL (WINAPI *SETFILEATTRIBUTESWPROC)(LPCWSTR, DWORD);
typedef BOOL (WINAPI *SETFILESECURITYAPROC)(LPCSTR, SECURITY_INFORMATION, PSECURITY_DESCRIPTOR);
typedef BOOL (WINAPI *SETFILESECURITYWPROC)(LPCWSTR, SECURITY_INFORMATION, PSECURITY_DESCRIPTOR);

#define WRITE_ACCESS (GENERIC_WRITE | GENERIC_ALL | DELETE | FILE_WRITE_DATA | FILE_APPEND_DATA)
#define KEPT_FLAGS   (FILE_FLAG_OVERLAPPED | FILE_FLAG_NO_BUFFERING | FILE_FLAG_WRITE_THROUGH | \
                      FILE_FLAG_SEQUENTIAL_SCAN | FILE_FLAG_RANDOM_ACCESS)

/* The trusted installer owns the protected files */
static BOOL IsProtectedW(PCWSTR FileName)
{
    static const SID_IDENTIFIER_AUTHORITY NtAuthority = { SECURITY_NT_AUTHORITY };
    static const ULONG Rids[] =
    {
        SECURITY_SERVICE_ID_BASE_RID, 956008885, 3418522649U, 1831038044, 1853292631, 2271478464U
    };
    ULONG_PTR Descriptor[(sizeof(SECURITY_DESCRIPTOR_RELATIVE) + SECURITY_MAX_SID_SIZE) / sizeof(ULONG_PTR) + 1];
    UCHAR TrustedInstaller[SECURITY_MAX_SID_SIZE];
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatusBlock;
    UNICODE_STRING NtName;
    PSID Owner = NULL;
    BOOLEAN Defaulted;
    NTSTATUS Status;
    HANDLE File;
    ULONG n;

    if (!FileName || !RtlDosPathNameToNtPathName_U(FileName, &NtName, NULL, NULL))
        return FALSE;
    InitializeObjectAttributes(&ObjectAttributes, &NtName, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtOpenFile(&File, READ_CONTROL, &ObjectAttributes, &IoStatusBlock,
                        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, FILE_NON_DIRECTORY_FILE);
    RtlFreeUnicodeString(&NtName);
    if (!NT_SUCCESS(Status))
        return FALSE;
    Status = NtQuerySecurityObject(File, OWNER_SECURITY_INFORMATION, Descriptor, sizeof(Descriptor), &n);
    NtClose(File);
    if (!NT_SUCCESS(Status) ||
        !NT_SUCCESS(RtlGetOwnerSecurityDescriptor(Descriptor, &Owner, &Defaulted)) || !Owner)
    {
        return FALSE;
    }

    RtlInitializeSid(TrustedInstaller, (PSID_IDENTIFIER_AUTHORITY)&NtAuthority, _countof(Rids));
    for (n = 0; n < _countof(Rids); n++)
        *RtlSubAuthoritySid(TrustedInstaller, n) = Rids[n];
    return RtlEqualSid(Owner, TrustedInstaller);
}

static BOOL IsProtectedA(PCSTR FileName)
{
    WCHAR Buffer[MAX_PATH];

    return FileName &&
           MultiByteToWideChar(AreFileApisANSI() ? CP_ACP : CP_OEMCP, 0, FileName, -1, Buffer, _countof(Buffer)) &&
           IsProtectedW(Buffer);
}

static BOOL Pretend(PCSTR Function)
{
    SHIM_WARN("%s: keeping a protected file\n", Function);
    SetLastError(ERROR_SUCCESS);
    return TRUE;
}

/* A failed call is repeated on a temporary file if a protected file was the reason */
static BOOL IsWriteDenied(HANDLE File, DWORD Access)
{
    return File == INVALID_HANDLE_VALUE && (Access & WRITE_ACCESS) && GetLastError() == ERROR_ACCESS_DENIED;
}

static HANDLE OpenTemporary(DWORD Access, DWORD ShareMode, LPSECURITY_ATTRIBUTES Security, DWORD Flags)
{
    WCHAR Path[MAX_PATH], FileName[MAX_PATH];
    HANDLE File;

    if (!GetTempPathW(_countof(Path), Path) || !GetTempFileNameW(Path, L"WRP", 0, FileName))
    {
        SetLastError(ERROR_ACCESS_DENIED);
        return INVALID_HANDLE_VALUE;
    }
    File = CreateFileW(FileName, Access, ShareMode, Security, CREATE_ALWAYS,
                       (Flags & KEPT_FLAGS) | FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    if (File == INVALID_HANDLE_VALUE)
    {
        DeleteFileW(FileName);
        SetLastError(ERROR_ACCESS_DENIED);
        return INVALID_HANDLE_VALUE;
    }
    Pretend("CreateFile");
    return File;
}

BOOL WINAPI SHIM_OBJ_NAME(APIHook_CopyFileA)(LPCSTR Source, LPCSTR Target, BOOL FailIfExists)
{
    if (CALL_SHIM(0, COPYFILEAPROC)(Source, Target, FailIfExists))
        return TRUE;
    if (GetLastError() != ERROR_ACCESS_DENIED)
        return FALSE;
    if (IsProtectedA(Target))
        return Pretend("CopyFileA");
    SetLastError(ERROR_ACCESS_DENIED);
    return FALSE;
}

BOOL WINAPI SHIM_OBJ_NAME(APIHook_CopyFileW)(LPCWSTR Source, LPCWSTR Target, BOOL FailIfExists)
{
    if (CALL_SHIM(1, COPYFILEWPROC)(Source, Target, FailIfExists))
        return TRUE;
    if (GetLastError() != ERROR_ACCESS_DENIED)
        return FALSE;
    if (IsProtectedW(Target))
        return Pretend("CopyFileW");
    SetLastError(ERROR_ACCESS_DENIED);
    return FALSE;
}

BOOL WINAPI SHIM_OBJ_NAME(APIHook_CopyFileExA)(LPCSTR Source, LPCSTR Target, LPPROGRESS_ROUTINE Progress,
                                               LPVOID Data, LPBOOL Cancel, DWORD Flags)
{
    if (CALL_SHIM(2, COPYFILEEXAPROC)(Source, Target, Progress, Data, Cancel, Flags))
        return TRUE;
    if (GetLastError() != ERROR_ACCESS_DENIED)
        return FALSE;
    if (IsProtectedA(Target))
        return Pretend("CopyFileExA");
    SetLastError(ERROR_ACCESS_DENIED);
    return FALSE;
}

BOOL WINAPI SHIM_OBJ_NAME(APIHook_CopyFileExW)(LPCWSTR Source, LPCWSTR Target, LPPROGRESS_ROUTINE Progress,
                                               LPVOID Data, LPBOOL Cancel, DWORD Flags)
{
    if (CALL_SHIM(3, COPYFILEEXWPROC)(Source, Target, Progress, Data, Cancel, Flags))
        return TRUE;
    if (GetLastError() != ERROR_ACCESS_DENIED)
        return FALSE;
    if (IsProtectedW(Target))
        return Pretend("CopyFileExW");
    SetLastError(ERROR_ACCESS_DENIED);
    return FALSE;
}

HANDLE WINAPI SHIM_OBJ_NAME(APIHook_CreateFileA)(LPCSTR FileName, DWORD Access, DWORD ShareMode,
                                                 LPSECURITY_ATTRIBUTES Security, DWORD Disposition,
                                                 DWORD Flags, HANDLE Template)
{
    HANDLE File = CALL_SHIM(4, CREATEFILEAPROC)(FileName, Access, ShareMode, Security, Disposition, Flags, Template);

    if (!IsWriteDenied(File, Access))
        return File;
    if (IsProtectedA(FileName))
        return OpenTemporary(Access, ShareMode, Security, Flags);
    SetLastError(ERROR_ACCESS_DENIED);
    return INVALID_HANDLE_VALUE;
}

HANDLE WINAPI SHIM_OBJ_NAME(APIHook_CreateFileW)(LPCWSTR FileName, DWORD Access, DWORD ShareMode,
                                                 LPSECURITY_ATTRIBUTES Security, DWORD Disposition,
                                                 DWORD Flags, HANDLE Template)
{
    HANDLE File = CALL_SHIM(5, CREATEFILEWPROC)(FileName, Access, ShareMode, Security, Disposition, Flags, Template);

    if (!IsWriteDenied(File, Access))
        return File;
    if (IsProtectedW(FileName))
        return OpenTemporary(Access, ShareMode, Security, Flags);
    SetLastError(ERROR_ACCESS_DENIED);
    return INVALID_HANDLE_VALUE;
}

/* The restore privilege lets the functions below succeed, so they have to look at the file first */

BOOL WINAPI SHIM_OBJ_NAME(APIHook_DeleteFileA)(LPCSTR FileName)
{
    if (IsProtectedA(FileName))
        return Pretend("DeleteFileA");
    return CALL_SHIM(6, DELETEFILEAPROC)(FileName);
}

BOOL WINAPI SHIM_OBJ_NAME(APIHook_DeleteFileW)(LPCWSTR FileName)
{
    if (IsProtectedW(FileName))
        return Pretend("DeleteFileW");
    return CALL_SHIM(7, DELETEFILEWPROC)(FileName);
}

static BOOL IsProtectedMoveA(PCSTR Source, PCSTR Target)
{
    return IsProtectedA(Source) ||
           (IsProtectedA(Target) && GetFileAttributesA(Source) != INVALID_FILE_ATTRIBUTES);
}

static BOOL IsProtectedMoveW(PCWSTR Source, PCWSTR Target)
{
    return IsProtectedW(Source) ||
           (IsProtectedW(Target) && GetFileAttributesW(Source) != INVALID_FILE_ATTRIBUTES);
}

BOOL WINAPI SHIM_OBJ_NAME(APIHook_MoveFileA)(LPCSTR Source, LPCSTR Target)
{
    if (IsProtectedMoveA(Source, Target))
        return Pretend("MoveFileA");
    return CALL_SHIM(8, MOVEFILEAPROC)(Source, Target);
}

BOOL WINAPI SHIM_OBJ_NAME(APIHook_MoveFileW)(LPCWSTR Source, LPCWSTR Target)
{
    if (IsProtectedMoveW(Source, Target))
        return Pretend("MoveFileW");
    return CALL_SHIM(9, MOVEFILEWPROC)(Source, Target);
}

BOOL WINAPI SHIM_OBJ_NAME(APIHook_MoveFileExA)(LPCSTR Source, LPCSTR Target, DWORD Flags)
{
    if (IsProtectedMoveA(Source, Target))
        return Pretend("MoveFileExA");
    return CALL_SHIM(10, MOVEFILEEXAPROC)(Source, Target, Flags);
}

BOOL WINAPI SHIM_OBJ_NAME(APIHook_MoveFileExW)(LPCWSTR Source, LPCWSTR Target, DWORD Flags)
{
    if (IsProtectedMoveW(Source, Target))
        return Pretend("MoveFileExW");
    return CALL_SHIM(11, MOVEFILEEXWPROC)(Source, Target, Flags);
}

BOOL WINAPI SHIM_OBJ_NAME(APIHook_SetFileAttributesA)(LPCSTR FileName, DWORD Attributes)
{
    if (IsProtectedA(FileName))
        return Pretend("SetFileAttributesA");
    return CALL_SHIM(12, SETFILEATTRIBUTESAPROC)(FileName, Attributes);
}

BOOL WINAPI SHIM_OBJ_NAME(APIHook_SetFileAttributesW)(LPCWSTR FileName, DWORD Attributes)
{
    if (IsProtectedW(FileName))
        return Pretend("SetFileAttributesW");
    return CALL_SHIM(13, SETFILEATTRIBUTESWPROC)(FileName, Attributes);
}

BOOL WINAPI SHIM_OBJ_NAME(APIHook_SetFileSecurityA)(LPCSTR FileName, SECURITY_INFORMATION Information,
                                                    PSECURITY_DESCRIPTOR Descriptor)
{
    if (IsProtectedA(FileName))
        return Pretend("SetFileSecurityA");
    return CALL_SHIM(14, SETFILESECURITYAPROC)(FileName, Information, Descriptor);
}

BOOL WINAPI SHIM_OBJ_NAME(APIHook_SetFileSecurityW)(LPCWSTR FileName, SECURITY_INFORMATION Information,
                                                    PSECURITY_DESCRIPTOR Descriptor)
{
    if (IsProtectedW(FileName))
        return Pretend("SetFileSecurityW");
    return CALL_SHIM(15, SETFILESECURITYWPROC)(FileName, Information, Descriptor);
}

#define SHIM_NUM_HOOKS  16
#define SHIM_SETUP_HOOKS \
    SHIM_HOOK(0, "KERNEL32.DLL", "CopyFileA", SHIM_OBJ_NAME(APIHook_CopyFileA)) \
    SHIM_HOOK(1, "KERNEL32.DLL", "CopyFileW", SHIM_OBJ_NAME(APIHook_CopyFileW)) \
    SHIM_HOOK(2, "KERNEL32.DLL", "CopyFileExA", SHIM_OBJ_NAME(APIHook_CopyFileExA)) \
    SHIM_HOOK(3, "KERNEL32.DLL", "CopyFileExW", SHIM_OBJ_NAME(APIHook_CopyFileExW)) \
    SHIM_HOOK(4, "KERNEL32.DLL", "CreateFileA", SHIM_OBJ_NAME(APIHook_CreateFileA)) \
    SHIM_HOOK(5, "KERNEL32.DLL", "CreateFileW", SHIM_OBJ_NAME(APIHook_CreateFileW)) \
    SHIM_HOOK(6, "KERNEL32.DLL", "DeleteFileA", SHIM_OBJ_NAME(APIHook_DeleteFileA)) \
    SHIM_HOOK(7, "KERNEL32.DLL", "DeleteFileW", SHIM_OBJ_NAME(APIHook_DeleteFileW)) \
    SHIM_HOOK(8, "KERNEL32.DLL", "MoveFileA", SHIM_OBJ_NAME(APIHook_MoveFileA)) \
    SHIM_HOOK(9, "KERNEL32.DLL", "MoveFileW", SHIM_OBJ_NAME(APIHook_MoveFileW)) \
    SHIM_HOOK(10, "KERNEL32.DLL", "MoveFileExA", SHIM_OBJ_NAME(APIHook_MoveFileExA)) \
    SHIM_HOOK(11, "KERNEL32.DLL", "MoveFileExW", SHIM_OBJ_NAME(APIHook_MoveFileExW)) \
    SHIM_HOOK(12, "KERNEL32.DLL", "SetFileAttributesA", SHIM_OBJ_NAME(APIHook_SetFileAttributesA)) \
    SHIM_HOOK(13, "KERNEL32.DLL", "SetFileAttributesW", SHIM_OBJ_NAME(APIHook_SetFileAttributesW)) \
    SHIM_HOOK(14, "ADVAPI32.DLL", "SetFileSecurityA", SHIM_OBJ_NAME(APIHook_SetFileSecurityA)) \
    SHIM_HOOK(15, "ADVAPI32.DLL", "SetFileSecurityW", SHIM_OBJ_NAME(APIHook_SetFileSecurityW))

#include <implement_shim.inl>
