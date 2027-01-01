/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A miniport reads and writes registry values in the subkeys of its adapter key
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/drivers/videoprt/videoprt.c"
#include <hostrt.h>
#include <stdlib.h>

#define NEW_KEY L"\\Video\\0000"
#define OLD_KEY L"\\Services\\v\\Device0"

static WCHAR FoundKey[256], FoundName[64], Created[8][256], Written[4][256], WrittenName[4][64], GivenName[64];
static ULONG Creates, Writes, Calls;

NTSTATUS NTAPI
RtlQueryRegistryValues(ULONG RelativeTo, PCWSTR Path, PRTL_QUERY_REGISTRY_TABLE Table, PVOID Context, PVOID Environment)
{
    ULONG Value = 5;

    HOST_CHECK(RelativeTo == RTL_REGISTRY_ABSOLUTE && (Table->Flags & RTL_QUERY_REGISTRY_REQUIRED));
    if (_wcsicmp(Path, FoundKey) != 0 || _wcsicmp(Table->Name, FoundName) != 0)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    return Table->QueryRoutine(Table->Name, REG_DWORD, &Value, sizeof(Value), Context, Table->EntryContext);
}

NTSTATUS NTAPI
RtlCreateRegistryKey(ULONG RelativeTo, PWSTR Path)
{
    HOST_CHECK(RelativeTo == RTL_REGISTRY_ABSOLUTE && Creates < RTL_NUMBER_OF(Created));
    wcscpy(Created[Creates++], Path);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
RtlWriteRegistryValue(ULONG RelativeTo, PCWSTR Path, PCWSTR Name, ULONG Type, PVOID Data, ULONG Length)
{
    HOST_CHECK(RelativeTo == RTL_REGISTRY_ABSOLUTE && Type == REG_BINARY && Length == 4 && Writes < RTL_NUMBER_OF(Written));
    wcscpy(Written[Writes], Path);
    wcscpy(WrittenName[Writes++], Name);
    return STATUS_SUCCESS;
}

static const char *
Text(PCWSTR Name)
{
    static char Buffers[4][256];
    static ULONG Next;
    char *Buffer = Buffers[Next++ % 4];
    ULONG i;

    for (i = 0; i < 255 && Name[i] != 0; i++)
        Buffer[i] = (char)Name[i];
    Buffer[i] = 0;
    return Buffer;
}

static VP_STATUS NTAPI
Routine(PVOID HwDeviceExtension, PVOID Context, PWSTR ValueName, PVOID ValueData, ULONG ValueLength)
{
    HOST_CHECK(Context == &Calls && ValueLength == 4 && *(PULONG)ValueData == 5);
    wcscpy(GivenName, ValueName);
    Calls++;
    return NO_ERROR;
}

static VOID
Read(PVIDEO_PORT_DEVICE_EXTENSION Adapter, PCWSTR Key, PCWSTR Name, PCWSTR Parameter, BOOLEAN Found)
{
    WCHAR Asked[128];
    VP_STATUS Status;

    wcscpy(FoundKey, Key);
    wcscpy(FoundName, Name);
    wcscpy(Asked, Parameter);
    Calls = 0;
    Status = VideoPortGetRegistryParameters(Adapter->MiniPortDeviceExtension, Asked, FALSE, Routine, &Calls);
    HOST_CHECK_MSG((Status == NO_ERROR) == Found && Calls == Found, "%s in %s: status %lu, %u value(s)", Text(Parameter), Text(Key),
                   (unsigned long)Status, (unsigned)Calls);
    HOST_CHECK_MSG(!Found || wcscmp(GivenName, Name) == 0, "%s: the miniport is given the name %s", Text(Parameter), Text(GivenName));
    HOST_CHECK_MSG(wcscmp(Asked, Parameter) == 0, "%s: the name of the miniport is changed", Text(Parameter));
}

static VOID
Write(PVIDEO_PORT_DEVICE_EXTENSION Adapter, PWSTR Parameter, ULONG Levels, PCWSTR Old, PCWSTR New, PCWSTR Name)
{
    ULONG Value = 5;

    Creates = Writes = 0;
    HOST_CHECK(VideoPortSetRegistryParameters(Adapter->MiniPortDeviceExtension, Parameter, &Value, sizeof(Value)) == NO_ERROR);
    HOST_CHECK_MSG(Writes == 2 && Creates == 2 * Levels, "%s: %u written, %u created", Text(Parameter), (unsigned)Writes, (unsigned)Creates);
    HOST_CHECK_MSG(wcscmp(Written[0], Old) == 0 && wcscmp(Written[1], New) == 0, "%s: written to %s and %s", Text(Parameter), Text(Written[0]), Text(Written[1]));
    HOST_CHECK_MSG(wcscmp(WrittenName[0], Name) == 0 && wcscmp(WrittenName[1], Name) == 0, "%s: written as %s", Text(Parameter), Text(WrittenName[0]));
}

int
main(void)
{
    PVIDEO_PORT_DEVICE_EXTENSION Adapter = calloc(1, sizeof(*Adapter) + 64);

    RtlInitUnicodeString(&Adapter->NewRegistryPath, NEW_KEY);
    RtlInitUnicodeString(&Adapter->RegistryPath, OLD_KEY);

    Read(Adapter, OLD_KEY, L"UseGTF", L"UseGTF", TRUE);
    Read(Adapter, NEW_KEY, L"UseGTF", L"UseGTF", TRUE);
    Read(Adapter, OLD_KEY L"\\Timings", L"Modes", L"Timings\\Modes", TRUE);
    Read(Adapter, NEW_KEY L"\\Timings", L"Modes", L"Timings\\Modes", TRUE);
    Read(Adapter, OLD_KEY L"\\Timings\\640,480\\60Hz", L"Supported", L"Timings\\640,480\\60Hz\\Supported", TRUE);
    Read(Adapter, OLD_KEY L"\\Timings\\640,480\\60Hz", L"", L"Timings\\640,480\\60Hz\\", TRUE);
    Read(Adapter, OLD_KEY, L"Modes", L"Timings\\Modes", FALSE);
    Read(Adapter, OLD_KEY, L"Rates", L"Modes", FALSE);

    Write(Adapter, L"GammaTable", 0, OLD_KEY, NEW_KEY, L"GammaTable");
    Write(Adapter, L"D3D\\Chips", 1, OLD_KEY L"\\D3D", NEW_KEY L"\\D3D", L"Chips");
    Write(Adapter, L"A\\B\\C", 2, OLD_KEY L"\\A\\B", NEW_KEY L"\\A\\B", L"C");
    HOST_CHECK(wcscmp(Created[0], OLD_KEY L"\\A") == 0 && wcscmp(Created[1], OLD_KEY L"\\A\\B") == 0);
    HOST_CHECK(wcscmp(Created[2], NEW_KEY L"\\A") == 0 && wcscmp(Created[3], NEW_KEY L"\\A\\B") == 0);

    HOST_CHECK(HostPoolAllocations == HostPoolFrees);
    free(Adapter);
    return HOST_CHECK_DONE();
}
