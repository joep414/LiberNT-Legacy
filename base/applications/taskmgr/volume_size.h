/*
 * PROJECT:     LiberNT Task Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Size of a volume, without a message box for a drive that has no disk
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <errhandlingapi.h>

static inline BOOL TmVolumeSize(const WCHAR* root, ULONGLONG* total)
{
    ULARGE_INTEGER available, size, unused;
    DWORD mode;
    BOOL changed = SetThreadErrorMode(GetThreadErrorMode() | SEM_FAILCRITICALERRORS, &mode);
    BOOL found = GetDiskFreeSpaceExW(root, &available, &size, &unused);

    if (changed)
        SetThreadErrorMode(mode, NULL);
    if (found)
        *total = size.QuadPart;
    return found;
}
