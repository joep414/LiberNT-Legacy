/*
 * PROJECT:     LiberNT Hardware Abstraction Layer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tells an I/O port debugger UART from a memory-mapped one
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#pragma once

static __inline BOOLEAN
HalpKdPortInIoSpace(
    _In_opt_ PUCHAR Port)
{
    return Port != NULL && (ULONG_PTR)Port <= MAXUSHORT;
}
