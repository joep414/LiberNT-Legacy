/*
 * PROJECT:     LiberNT Boot Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Startup settings and diagnostic boot options
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "winload.h"
#include <blstartup.h>

VOID
AppendBootTimeOptions(
    _Inout_updates_z_(BootOptionsSize) PSTR BootOptions,
    _In_ SIZE_T BootOptionsSize,
    _In_ PBM_STARTUP Startup)
{
    BlApplyStartupProfile(BootOptions, BootOptionsSize, Startup->Profile);

    if (Startup->LastStartFailed && BootOptionsSize >= sizeof(CHAR))
        BlStartupUpdateOptions(BootOptions, BootOptionsSize, "LASTSTARTFAILED", "/LASTSTARTFAILED");
}
