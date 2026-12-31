/*
 * PROJECT:     ReactOS slc.dll
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Software licensing client
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#include <stdarg.h>
#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winerror.h>
#include <winreg.h>
#define NTOS_MODE_USER
#include <ndk/exfuncs.h>
#include <ndk/rtlfuncs.h>

#define NDEBUG
#include <debug.h>

#define SL_E_VALUE_NOT_FOUND     ((HRESULT)0xC004F012L)
#define SL_E_DATATYPE_MISMATCHED ((HRESULT)0xC004F01EL)

static
HRESULT
QueryLicenseValue(
    _In_ PCWSTR ValueName,
    _Out_ PULONG Type,
    _Out_writes_bytes_to_opt_(Size, *ResultSize) PVOID Data,
    _In_ ULONG Size,
    _Out_ PULONG ResultSize)
{
    UNICODE_STRING Name;
    NTSTATUS Status;

    Status = RtlInitUnicodeStringEx(&Name, ValueName);
    if (NT_SUCCESS(Status))
        Status = NtQueryLicenseValue(&Name, Type, Data, Size, ResultSize);

    if (NT_SUCCESS(Status))
        return S_OK;
    if (Status == STATUS_OBJECT_NAME_NOT_FOUND)
        return SL_E_VALUE_NOT_FOUND;
    return HRESULT_FROM_NT(Status);
}

BOOL
WINAPI
DllMain(HINSTANCE hinstDLL, DWORD dwReason, LPVOID lpvReserved)
{
    switch (dwReason)
    {
        case DLL_PROCESS_ATTACH:
            DisableThreadLibraryCalls(hinstDLL);
            break;
    }
    return TRUE;
}

HRESULT
WINAPI
SLRegisterWindowsEvent(PVOID Arg1, PVOID Arg2)
{
    UNREFERENCED_PARAMETER(Arg1);
    UNREFERENCED_PARAMETER(Arg2);

    DPRINT1("SLRegisterWindowsEvent: stub\n");
    return E_NOTIMPL;
}

HRESULT
WINAPI
SLUnregisterWindowsEvent(PVOID Arg1, PVOID Arg2)
{
    UNREFERENCED_PARAMETER(Arg1);
    UNREFERENCED_PARAMETER(Arg2);

    DPRINT1("SLUnregisterWindowsEvent: stub\n");
    return E_NOTIMPL;
}

HRESULT
WINAPI
SLGetWindowsInformation(
    _In_ PCWSTR ValueName,
    _Out_opt_ UINT *DataType,
    _Out_ UINT *DataSize,
    _Outptr_result_bytebuffer_(*DataSize) PBYTE *Data)
{
    ULONG Type, Size = 0, Allocated;
    PBYTE Buffer = NULL;
    HRESULT Result;

    if (!ValueName || !DataSize || !Data)
        return E_INVALIDARG;

    /* The value can grow between the two queries */
    for (;;)
    {
        Allocated = Size;
        Result = QueryLicenseValue(ValueName, &Type, Buffer, Allocated, &Size);
        if (Result != HRESULT_FROM_NT(STATUS_BUFFER_TOO_SMALL) || Size <= Allocated)
            break;

        if (Buffer)
            LocalFree(Buffer);
        Buffer = LocalAlloc(LMEM_FIXED, Size);
        if (!Buffer)
            return E_OUTOFMEMORY;
    }

    if (FAILED(Result))
    {
        if (Buffer)
            LocalFree(Buffer);
        return Result;
    }

    if (DataType)
        *DataType = Type;
    *DataSize = Size;
    *Data = Buffer;
    return S_OK;
}

HRESULT
WINAPI
SLGetWindowsInformationDWORD(
    _In_ PCWSTR ValueName,
    _Out_ DWORD *Value)
{
    ULONG Type, Size, Data;
    HRESULT Result;

    if (!ValueName || !Value)
        return E_INVALIDARG;

    Result = QueryLicenseValue(ValueName, &Type, &Data, sizeof(Data), &Size);
    if (Result == HRESULT_FROM_NT(STATUS_BUFFER_TOO_SMALL) ||
        (SUCCEEDED(Result) && (Type != REG_DWORD || Size != sizeof(Data))))
    {
        return SL_E_DATATYPE_MISMATCHED;
    }

    if (SUCCEEDED(Result))
        *Value = Data;
    return Result;
}
