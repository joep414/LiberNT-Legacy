/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the file protection functions that sfc.dll exports by ordinal
 */

#include <apitest.h>

#ifdef _M_IX86
/* Calls a stdcall function with eight zero arguments and counts those it removes */
static ULONG CallCounted(FARPROC Function, ULONG *Result)
{
    ULONG Removed;

    __asm__ __volatile__(
        "pushl %%esi\n\t"
        "movl %%esp, %%esi\n\t"
        "pushl $0\n\tpushl $0\n\tpushl $0\n\tpushl $0\n\t"
        "pushl $0\n\tpushl $0\n\tpushl $0\n\tpushl $0\n\t"
        "call *%%eax\n\t"
        "movl %%esp, %%ecx\n\t"
        "subl %%esi, %%ecx\n\t"
        "addl $32, %%ecx\n\t"
        "movl %%esi, %%esp\n\t"
        "popl %%esi\n\t"
        : "=a"(*Result), "=c"(Removed)
        : "a"(Function)
        : "edx", "memory", "cc");
    return Removed / sizeof(ULONG);
}
#endif

/* The function has no return value */
#define NO_RESULT 0xffffffff

START_TEST(ProtectionOrdinals)
{
#ifdef _M_IX86
    static const struct
    {
        ULONG Ordinal;
        ULONG Arguments;
        ULONG Result;
        PCSTR Name;
    } Functions[] =
    {
        { 1, 7, ERROR_CALL_NOT_IMPLEMENTED, "SfcInitProt" },
        { 2, 0, NO_RESULT, "SfcTerminateWatcherThread" },
        { 3, 1, 0, "SfcConnectToServer" },
        { 4, 1, NO_RESULT, "SfcClose" },
        { 5, 3, 0, "SfcFileException" },
        { 6, 2, 0, "SfcInitiateScan" },
        { 7, 7, 0, "SfcInstallProtectedFiles" },
        { 8, 3, ERROR_CALL_NOT_IMPLEMENTED, "SfpInstallCatalog" },
        { 9, 2, ERROR_CALL_NOT_IMPLEMENTED, "SfpDeleteCatalog" },
    };
    HMODULE Module = LoadLibraryW(L"sfc.dll");
    FARPROC Function;
    ULONG Index, Arguments, Result;

    ok(Module != NULL, "sfc.dll did not load\n");
    if (!Module)
        return;

    for (Index = 0; Index < RTL_NUMBER_OF(Functions); Index++)
    {
        Function = GetProcAddress(Module, (PCSTR)(ULONG_PTR)Functions[Index].Ordinal);
        ok(Function != NULL, "%s is missing\n", Functions[Index].Name);
        if (!Function)
            continue;

        SetLastError(0xdeadbeef);
        Arguments = CallCounted(Function, &Result);
        ok(Arguments == Functions[Index].Arguments, "%s takes %lu arguments\n", Functions[Index].Name, Arguments);
        ok(Functions[Index].Result == NO_RESULT || Result == Functions[Index].Result, "%s returned 0x%lx, error 0x%lx\n",
           Functions[Index].Name, Result, GetLastError());
    }
#else
    skip("The argument count shows only in x86 code\n");
#endif
}
