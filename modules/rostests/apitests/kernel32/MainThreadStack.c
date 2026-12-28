/*
 * PROJECT:     LiberNT API Tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for the stack a program's first thread gets, and for running out of it
 */

#include "precomp.h"
#include <ndk/psfuncs.h>

static
BOOL
WriteProgram(
    _In_ PCWSTR Path,
    _In_ DWORD StackReserve,
    _In_ DWORD StackCommit)
{
    WCHAR Self[MAX_PATH];
    IMAGE_DOS_HEADER DosHeader;
    IMAGE_NT_HEADERS NtHeaders;
    HANDLE File;
    DWORD Done;
    BOOL Result;

    GetModuleFileNameW(NULL, Self, _countof(Self));
    SetFileAttributesW(Path, FILE_ATTRIBUTE_NORMAL);
    if (!CopyFileW(Self, Path, FALSE))
        return FALSE;

    SetFileAttributesW(Path, FILE_ATTRIBUTE_NORMAL);
    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;

    Result = ReadFile(File, &DosHeader, sizeof(DosHeader), &Done, NULL) && Done == sizeof(DosHeader) &&
             SetFilePointer(File, DosHeader.e_lfanew, NULL, FILE_BEGIN) == (DWORD)DosHeader.e_lfanew &&
             ReadFile(File, &NtHeaders, sizeof(NtHeaders), &Done, NULL) && Done == sizeof(NtHeaders);
    if (Result)
    {
        NtHeaders.OptionalHeader.SizeOfStackReserve = StackReserve;
        NtHeaders.OptionalHeader.SizeOfStackCommit = StackCommit;
        Result = SetFilePointer(File, DosHeader.e_lfanew, NULL, FILE_BEGIN) == (DWORD)DosHeader.e_lfanew &&
                 WriteFile(File, &NtHeaders, sizeof(NtHeaders), &Done, NULL) && Done == sizeof(NtHeaders);
    }
    CloseHandle(File);
    return Result;
}

static
BOOL
StartSuspended(
    _In_ PCWSTR Path,
    _In_ DWORD StackReserve,
    _In_ DWORD StackCommit,
    _Out_ PPROCESS_INFORMATION Process,
    _Out_ PTEB Teb)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    THREAD_BASIC_INFORMATION Basic;
    NTSTATUS Status;
    BOOL Result;

    Result = WriteProgram(Path, StackReserve, StackCommit);
    ok(Result, "Writing the program failed: %lu\n", GetLastError());
    if (!Result)
        return FALSE;

    Result = CreateProcessW(Path, NULL, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &Startup, Process);
    ok(Result, "CreateProcessW failed: %lu\n", GetLastError());
    if (!Result)
        return FALSE;

    Status = NtQueryInformationThread(Process->hThread, ThreadBasicInformation, &Basic, sizeof(Basic), NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    Result = NT_SUCCESS(Status) && ReadProcessMemory(Process->hProcess, Basic.TebBaseAddress, Teb, sizeof(*Teb), NULL);
    ok(Result, "Reading the TEB failed: %lu\n", GetLastError());
    return TRUE;
}

static
VOID
EndProgram(
    _In_ PCWSTR Path,
    _In_ PPROCESS_INFORMATION Process)
{
    TerminateProcess(Process->hProcess, 0);
    WaitForSingleObject(Process->hProcess, 10000);
    CloseHandle(Process->hThread);
    CloseHandle(Process->hProcess);
    DeleteFileW(Path);
}

/* A commit that does not fit in the reserve grows the reserve to a whole number of megabytes */
static
VOID
TestReserve(
    _In_ PCWSTR Path)
{
    static const struct
    {
        DWORD Reserve;
        DWORD Commit;
        DWORD Expected;
    } Tests[] =
    {
        { 0x010000, 0x010000, 0x100000 },
        { 0x010000, 0x020000, 0x100000 },
        { 0x100000, 0x180000, 0x200000 },
        { 0x040000, 0x001000, 0x040000 },
        { 0x200000, 0x001000, 0x200000 },
    };
    PROCESS_INFORMATION Process;
    TEB Teb;
    ULONG i;

    for (i = 0; i < _countof(Tests); i++)
    {
        SIZE_T Size;

        ZeroMemory(&Teb, sizeof(Teb));
        if (!StartSuspended(Path, Tests[i].Reserve, Tests[i].Commit, &Process, &Teb))
            continue;

        Size = (ULONG_PTR)Teb.NtTib.StackBase - (ULONG_PTR)Teb.DeallocationStack;
        ok(Size == Tests[i].Expected, "Reserve 0x%lx, commit 0x%lx: the stack is 0x%lx bytes, expected 0x%lx\n",
           Tests[i].Reserve, Tests[i].Commit, (ULONG)Size, Tests[i].Expected);
        EndProgram(Path, &Process);
    }
}

#if defined(_M_IX86) || defined(_M_AMD64)
/* An exception that finds no room on the stack ends the program, and nothing else */
static
VOID
TestNoRoom(
    _In_ PCWSTR Path,
    _In_ BOOL AtGuardPage)
{
    PROCESS_INFORMATION Process;
    CONTEXT Context;
    ULONG_PTR Stack;
    DWORD Wait, ExitCode = 0;
    TEB Teb;

    ZeroMemory(&Teb, sizeof(Teb));
    if (!StartSuspended(Path, 0x10000, 0xE000, &Process, &Teb))
        return;

    Stack = AtGuardPage ? (ULONG_PTR)Teb.NtTib.StackLimit + 0x100 : 0x100;
    Context.ContextFlags = CONTEXT_CONTROL;
    ok(GetThreadContext(Process.hThread, &Context), "GetThreadContext failed: %lu\n", GetLastError());
#ifdef _M_IX86
    Context.Eip = 0;
    Context.Esp = Stack;
#else
    Context.Rip = 0;
    Context.Rsp = Stack;
#endif
    ok(SetThreadContext(Process.hThread, &Context), "SetThreadContext failed: %lu\n", GetLastError());

    ResumeThread(Process.hThread);
    Wait = WaitForSingleObject(Process.hProcess, 30000);
    ok(Wait == WAIT_OBJECT_0, "Stack %p: the program did not end: %lu\n", (PVOID)Stack, Wait);
    if (Wait == WAIT_OBJECT_0)
    {
        GetExitCodeProcess(Process.hProcess, &ExitCode);
        ok(ExitCode == STATUS_ACCESS_VIOLATION || (AtGuardPage && ExitCode == STATUS_STACK_OVERFLOW),
           "Stack %p: the program ended with 0x%lx\n", (PVOID)Stack, ExitCode);
    }
    EndProgram(Path, &Process);
}
#endif

START_TEST(MainThreadStack)
{
    WCHAR Directory[MAX_PATH], Path[MAX_PATH];

    GetTempPathW(_countof(Directory), Directory);
    StringCchPrintfW(Path, _countof(Path), L"%lsMainThreadStack.exe", Directory);

    TestReserve(Path);
#if defined(_M_IX86) || defined(_M_AMD64)
    TestNoRoom(Path, FALSE);
    TestNoRoom(Path, TRUE);
#endif
}
