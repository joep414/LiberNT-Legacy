/*
 * PROJECT:     LiberNT CRT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     x87 copy of the Bessel functions of order zero and one
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "libm_x87.h"

#define _j0 __libm_x87_core_j0
#define _j1 __libm_x87_core_j1
#define _y0 __libm_x87_core_y0
#define _y1 __libm_x87_core_y1

#include "../../bessel01.c"
