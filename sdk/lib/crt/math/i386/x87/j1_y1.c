/*
 * PROJECT:     LiberNT CRT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     x87 copy of _j1 and _y1 for CPUs without SSE2
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#include "libm_x87.h"

#define _j1 __libm_x87_core_j1
#define _y1 __libm_x87_core_y1

#include "../../j1_y1.c"
