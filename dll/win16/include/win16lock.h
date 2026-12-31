/*
 * PROJECT:     LiberNT 16-bit support
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Leaves the Win16 lock around calls that can wait for another thread
 * COPYRIGHT:   Copyright 2026 The LiberNT Project
 */

#pragma once

#include "wine/winbase16.h"

#define UNLOCKED(call) \
({ \
    DWORD _locks; \
    ReleaseThunkLock( &_locks ); \
    __typeof__(call) _ret = (call); \
    RestoreThunkLock( _locks ); \
    _ret; \
})
