/*
 * PROJECT:     LiberNT ucrtbase.dll
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     x87 copy of asinh for CPUs without SSE2
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "../../../../sdk/lib/crt/math/i386/x87/libm_x87.h"

#define asinh __libm_x87_core_asinh

#include "../../../../sdk/lib/crt/math/asinh.c"
