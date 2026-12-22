/*
 * PROJECT:     LiberNT CRT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     x87 copy of coshf for CPUs without SSE2
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "libm_x87.h"

#define coshf __libm_x87_core_coshf

#include "../../libm_sse2/coshf.c"
