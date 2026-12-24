/*
 * PROJECT:     LiberNT Task Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Name of the architecture a process runs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

static inline const WCHAR* TmMachineName(USHORT machine)
{
    switch (machine)
    {
    case IMAGE_FILE_MACHINE_I386:    return L"x86";
    case IMAGE_FILE_MACHINE_AMD64:
    case IMAGE_FILE_MACHINE_ARM64EC: return L"x64";
    case IMAGE_FILE_MACHINE_ARM64:   return L"ARM64";
    case IMAGE_FILE_MACHINE_RISCV64: return L"RISCV64";
    default:                         return L"";
    }
}
