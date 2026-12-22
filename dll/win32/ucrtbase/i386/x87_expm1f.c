/*
 * PROJECT:     LiberNT ucrtbase.dll
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     x87 copy of expm1f for CPUs without SSE2
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "../../../../sdk/lib/crt/math/i386/x87/libm_x87.h"

#define expm1f __libm_x87_core_expm1f

#include "../../../../sdk/lib/crt/math/expm1f.c"
