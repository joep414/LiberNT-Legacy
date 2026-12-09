/*
 * PROJECT:     LiberNT CRT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     x87 copy of _j0 and _y0 for CPUs without SSE2
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#include "libm_x87.h"

#define _j0 __libm_x87_core_j0
#define _y0 __libm_x87_core_y0

#include "../../j0_y0.c"
