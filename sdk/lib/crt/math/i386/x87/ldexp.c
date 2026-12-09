/*
 * PROJECT:     LiberNT CRT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     x87 copy of ldexp for CPUs without SSE2
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#include "libm_x87.h"

#define ldexp __libm_x87_core_ldexp

#include "../../ldexp.c"
