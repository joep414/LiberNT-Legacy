/*
 * PROJECT:     LiberNT Direct3D
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Outputs a wined3d adapter drives when the display has no WDDM owner
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#pragma once

static inline BOOL wined3d_adapter_may_lack_kmt(BOOL no3d)
{
    return no3d;
}

static inline BOOL wined3d_output_usable(BOOL adapter_has_kmt, BOOL display_has_wddm_owner)
{
    return adapter_has_kmt == display_has_wddm_owner;
}

static inline BOOL wined3d_adapter_needs_no3d_fallback(BOOL no3d, SIZE_T output_count)
{
    return !no3d && !output_count;
}

static inline BOOL wined3d_no3d_renders(BOOL adapter_has_kmt, BOOL hal)
{
    return adapter_has_kmt || !hal;
}

static inline BOOL wined3d_no3d_uses_primary_luid(BOOL have_primary_luid, BOOL primary_has_wddm_owner)
{
    return have_primary_luid && primary_has_wddm_owner;
}
