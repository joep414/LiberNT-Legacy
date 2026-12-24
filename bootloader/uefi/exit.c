/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     UEFI boot services exit for the x86 OS loaders
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "../winload/winload.h"
#include <blefi.h>

VOID
FwExitBootServices(VOID)
{
    UefiLeaveBootServices();
}

#ifdef _M_IX86
VOID
FwAddLegacyDevices(
    _In_ PCONFIGURATION_COMPONENT_DATA System)
{
    /* UEFI implies ACPI, which describes the devices */
    UNREFERENCED_PARAMETER(System);
}
#endif
