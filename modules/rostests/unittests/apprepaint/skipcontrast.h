/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Keep the high contrast query of a test program away from the system
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

static BOOL (WINAPI *RealParameters)(UINT, UINT, PVOID, UINT);

static BOOL WINAPI
NoContrast(UINT Action, UINT Param, PVOID Data, UINT Flags)
{
    if (Action == SPI_GETHIGHCONTRAST)
        return FALSE;
    return RealParameters(Action, Param, Data, Flags);
}

/* The scheme name that SPI_GETHIGHCONTRAST returns corrupts the heap of a GDI+ process on Windows 11 */
static void
SkipContrast(void)
{
    PBYTE Base = (PBYTE)GetModuleHandleW(NULL);
    PIMAGE_NT_HEADERS Headers = (PIMAGE_NT_HEADERS)(Base + ((PIMAGE_DOS_HEADER)Base)->e_lfanew);
    PIMAGE_DATA_DIRECTORY Directory = &Headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    PVOID Old = (PVOID)GetProcAddress(GetModuleHandleW(L"user32.dll"), "SystemParametersInfoW");

    RealParameters = (BOOL (WINAPI *)(UINT, UINT, PVOID, UINT))Old;
    for (PIMAGE_IMPORT_DESCRIPTOR Import = (PIMAGE_IMPORT_DESCRIPTOR)(Base + Directory->VirtualAddress); Import->Name; Import++)
    {
        for (PVOID *Thunk = (PVOID *)(Base + Import->FirstThunk); *Thunk; Thunk++)
        {
            DWORD Protection;

            if (*Thunk != Old || !VirtualProtect(Thunk, sizeof(*Thunk), PAGE_READWRITE, &Protection))
                continue;
            *Thunk = (PVOID)NoContrast;
            VirtualProtect(Thunk, sizeof(*Thunk), Protection, &Protection);
        }
    }
}
