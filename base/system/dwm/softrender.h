/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Decides whether the CPU can compose the desktop on a software renderer
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */
#pragma once

static __inline BOOL
DwmSoftwareRendererUsable(WORD ProcessorArchitecture, BOOL Sse2)
{
    return ProcessorArchitecture != PROCESSOR_ARCHITECTURE_INTEL || Sse2;
}
