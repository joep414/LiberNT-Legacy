/*
 * PROJECT:     LiberNT 16-bit support
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Raises the exception for a call to an unimplemented 16-bit export
 * COPYRIGHT:   Copyright 2026 The LiberNT Project
 */

#include <stdarg.h>
#include <windef.h>
#include <winbase.h>
#include <wine/exception.h>

void __cdecl
__wine_spec_unimplemented_stub(const char *Module, const char *Function)
{
    ULONG_PTR Arguments[2] = { (ULONG_PTR)Module, (ULONG_PTR)Function };

    for (;;) RaiseException(EXCEPTION_WINE_STUB, EXCEPTION_NONCONTINUABLE, 2, Arguments);
}
