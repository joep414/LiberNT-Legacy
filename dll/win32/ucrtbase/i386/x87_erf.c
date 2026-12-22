/*
 * PROJECT:     LiberNT ucrtbase.dll
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     x87 copy of erf and erfc for CPUs without SSE2
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "../../../../sdk/lib/crt/math/i386/x87/libm_x87.h"

#define erf __libm_x87_core_erf
#define erfc __libm_x87_core_erfc

#include "../../../../sdk/lib/crt/math/erf.c"
