/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests which CPUs the compositor accepts for software composition
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include "../../../../base/system/dwm/softrender.h"

START_TEST(software_renderer)
{
    ok_int(DwmSoftwareRendererUsable(PROCESSOR_ARCHITECTURE_INTEL, FALSE), FALSE);
    ok_int(DwmSoftwareRendererUsable(PROCESSOR_ARCHITECTURE_INTEL, TRUE), TRUE);
    ok_int(DwmSoftwareRendererUsable(PROCESSOR_ARCHITECTURE_AMD64, FALSE), TRUE);
    ok_int(DwmSoftwareRendererUsable(PROCESSOR_ARCHITECTURE_AMD64, TRUE), TRUE);
    ok_int(DwmSoftwareRendererUsable(PROCESSOR_ARCHITECTURE_ARM64, FALSE), TRUE);
}
