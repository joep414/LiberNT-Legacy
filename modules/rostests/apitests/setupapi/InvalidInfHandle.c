/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests how the INF functions treat handles that SetupAPI did not create
 */

#include <apitest.h>
#include <winuser.h>
#include <winreg.h>
#include <prsht.h>
#include <setupapi.h>

/* An application can carry a private INF library and hand its handles to
 * SetupAPI, so the handle may point to readable memory of another layout. */
static void Test_Handle(const char *Name, HINF Inf)
{
    INFCONTEXT Context;
    CHAR Buffer[64];
    DWORD Error;
    LONG Count;
    BOOL Ret;
    DWORD Size;
    UINT Needed;

#define CHECK_FALSE(call) \
    SetLastError(0xdeadbeef); \
    Ret = call; \
    Error = GetLastError(); \
    ok(!Ret, "%s: " #call " succeeded\n", Name); \
    ok(Error == ERROR_INVALID_HANDLE, "%s: " #call " gave error 0x%lx\n", Name, Error)

    SetLastError(0xdeadbeef);
    Count = SetupGetLineCountA(Inf, "Version");
    Error = GetLastError();
    ok(Count == -1, "%s: SetupGetLineCountA returned %ld\n", Name, Count);
    ok(Error == ERROR_INVALID_HANDLE, "%s: SetupGetLineCountA gave error 0x%lx\n", Name, Error);

    SetLastError(0xdeadbeef);
    Count = SetupGetLineCountW(Inf, L"Version");
    Error = GetLastError();
    ok(Count == -1, "%s: SetupGetLineCountW returned %ld\n", Name, Count);
    ok(Error == ERROR_INVALID_HANDLE, "%s: SetupGetLineCountW gave error 0x%lx\n", Name, Error);

    CHECK_FALSE(SetupFindFirstLineA(Inf, "Version", NULL, &Context));
    CHECK_FALSE(SetupFindFirstLineW(Inf, L"Version", L"Signature", &Context));
    CHECK_FALSE(SetupGetLineByIndexA(Inf, "Version", 0, &Context));
    CHECK_FALSE(SetupGetLineByIndexW(Inf, L"Version", 0, &Context));
    CHECK_FALSE(SetupEnumInfSectionsA(Inf, 0, Buffer, sizeof(Buffer), &Needed));
    CHECK_FALSE(SetupEnumInfSectionsW(Inf, 0, (PWSTR)Buffer, sizeof(Buffer) / sizeof(WCHAR), &Needed));

    if (Inf)
    {
        CHECK_FALSE(SetupGetLineTextA(NULL, Inf, "Version", "Signature", Buffer, sizeof(Buffer), &Size));
    }

    /* Windows gives ERROR_INVALID_PARAMETER where the handle is no readable memory */
    SetLastError(0xdeadbeef);
    Ret = SetupOpenAppendInfFileW(NULL, Inf, NULL);
    Error = GetLastError();
    ok(!Ret, "%s: SetupOpenAppendInfFileW succeeded\n", Name);
    ok(Error == ERROR_INVALID_HANDLE || Error == ERROR_INVALID_PARAMETER,
       "%s: SetupOpenAppendInfFileW gave error 0x%lx\n", Name, Error);

    SetupCloseInfFile(Inf);
}

START_TEST(InvalidInfHandle)
{
    BYTE *Memory;

    Test_Handle("NULL", NULL);
    Test_Handle("INVALID_HANDLE_VALUE", INVALID_HANDLE_VALUE);
    Test_Handle("unmapped", (HINF)(ULONG_PTR)0x1000);

    Memory = VirtualAlloc(NULL, 0x2000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    ok(Memory != NULL, "VirtualAlloc failed\n");
    if (!Memory)
        return;

    Test_Handle("zeroed", (HINF)Memory);
    FillMemory(Memory, 0x2000, 0x55);
    Test_Handle("filled", (HINF)Memory);

    VirtualFree(Memory, 0, MEM_RELEASE);
}
