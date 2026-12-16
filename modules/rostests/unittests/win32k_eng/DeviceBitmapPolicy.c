/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the win32k device bitmap and acceleration level policy
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <wingdi.h>
#include <winddi.h>
#include <devbmp.h>

#define ALL_HOOKS (HOOK_BITBLT | HOOK_STRETCHBLT | HOOK_PLGBLT | HOOK_TEXTOUT | HOOK_PAINT | \
                   HOOK_STROKEPATH | HOOK_FILLPATH | HOOK_STROKEANDFILLPATH | HOOK_LINETO | \
                   HOOK_COPYBITS | HOOK_SYNCHRONIZE | HOOK_STRETCHBLTROP | HOOK_TRANSPARENTBLT | \
                   HOOK_ALPHABLEND | HOOK_GRADIENTFILL)

static
void
TestHookFilter(void)
{
    ULONG Level;

    ok_hex(EngpFilterHooksForAccelLevel(0, ALL_HOOKS), ALL_HOOKS);
    ok_hex(EngpFilterHooksForAccelLevel(1, ALL_HOOKS), ALL_HOOKS);

    for (Level = 2; Level <= 3; Level++)
    {
        FLONG Hooks = EngpFilterHooksForAccelLevel(Level, ALL_HOOKS);

        ok(!(Hooks & HOOK_STRETCHBLT), "Level %lu kept DrvStretchBlt\n", Level);
        ok(!(Hooks & HOOK_FILLPATH), "Level %lu kept DrvFillPath\n", Level);
        ok(!(Hooks & HOOK_GRADIENTFILL), "Level %lu kept DrvGradientFill\n", Level);
        ok(!(Hooks & HOOK_LINETO), "Level %lu kept DrvLineTo\n", Level);
        ok(!(Hooks & HOOK_ALPHABLEND), "Level %lu kept DrvAlphaBlend\n", Level);
        ok(!(Hooks & HOOK_TRANSPARENTBLT), "Level %lu kept DrvTransparentBlt\n", Level);
        ok_hex(Hooks, HOOK_BITBLT | HOOK_PLGBLT | HOOK_TEXTOUT | HOOK_PAINT | HOOK_STROKEPATH |
                      HOOK_STROKEANDFILLPATH | HOOK_COPYBITS | HOOK_SYNCHRONIZE | HOOK_STRETCHBLTROP);
    }

    for (Level = 4; Level <= 5; Level++)
    {
        ok_hex(EngpFilterHooksForAccelLevel(Level, ALL_HOOKS),
               HOOK_BITBLT | HOOK_COPYBITS | HOOK_TEXTOUT | HOOK_STROKEPATH | HOOK_SYNCHRONIZE);
    }

    ok_hex(EngpFilterHooksForAccelLevel(4, HOOK_COPYBITS | HOOK_ALPHABLEND), HOOK_COPYBITS);
    ok_hex(EngpFilterHooksForAccelLevel(2, 0), 0);
}

static
void
TestLevelFeatures(void)
{
    ok_int(EngpAccelLevelAllowsDeviceBitmaps(0), TRUE);
    ok_int(EngpAccelLevelAllowsDeviceBitmaps(1), FALSE);
    ok_int(EngpAccelLevelAllowsDeviceBitmaps(5), FALSE);

    ok_int(EngpAccelLevelAllowsDirectDraw(0), TRUE);
    ok_int(EngpAccelLevelAllowsDirectDraw(2), TRUE);
    ok_int(EngpAccelLevelAllowsDirectDraw(3), FALSE);
    ok_int(EngpAccelLevelAllowsDirectDraw(5), FALSE);

    ok_int(EngpAccelLevelAllowsEscape(0), TRUE);
    ok_int(EngpAccelLevelAllowsEscape(3), TRUE);
    ok_int(EngpAccelLevelAllowsEscape(4), FALSE);
    ok_int(EngpAccelLevelAllowsEscape(5), FALSE);
}

static
void
TestDeviceBitmapRequest(void)
{
    ok_int(EngpWantsDeviceBitmap(TRUE, TRUE, 0, BMF_32BPP, BMF_32BPP), TRUE);
    ok_int(EngpWantsDeviceBitmap(FALSE, TRUE, 0, BMF_32BPP, BMF_32BPP), FALSE);
    ok_int(EngpWantsDeviceBitmap(TRUE, FALSE, 0, BMF_32BPP, BMF_32BPP), FALSE);
    ok_int(EngpWantsDeviceBitmap(TRUE, TRUE, 1, BMF_32BPP, BMF_32BPP), FALSE);
    ok_int(EngpWantsDeviceBitmap(TRUE, TRUE, 0, BMF_1BPP, BMF_32BPP), FALSE);
    ok_int(EngpWantsDeviceBitmap(TRUE, TRUE, 0, BMF_16BPP, BMF_32BPP), FALSE);

    ok_int(EngpClassifyDeviceBitmap(NULL), EngpDevBitmapGdiManaged);
    ok_int(EngpClassifyDeviceBitmap((HBITMAP)(ULONG_PTR)DDI_ERROR), EngpDevBitmapFailed);
    ok_int(EngpClassifyDeviceBitmap((HBITMAP)(LONG_PTR)-1), EngpDevBitmapFailed);
    ok_int(EngpClassifyDeviceBitmap((HBITMAP)(ULONG_PTR)0x1234), EngpDevBitmapDriverManaged);

    ok_int(EngpDeviceBitmapMatches(TRUE, 64, 32, BMF_32BPP, 64, 32, BMF_32BPP), TRUE);
    ok_int(EngpDeviceBitmapMatches(FALSE, 64, 32, BMF_32BPP, 64, 32, BMF_32BPP), FALSE);
    ok_int(EngpDeviceBitmapMatches(TRUE, 32, 32, BMF_32BPP, 64, 32, BMF_32BPP), FALSE);
    ok_int(EngpDeviceBitmapMatches(TRUE, 64, 64, BMF_32BPP, 64, 32, BMF_32BPP), FALSE);
    ok_int(EngpDeviceBitmapMatches(TRUE, 64, 32, BMF_16BPP, 64, 32, BMF_32BPP), FALSE);

    ok_int(EngpSurfaceIsDriverBitmap(TRUE, FALSE, TRUE), TRUE);
    ok_int(EngpSurfaceIsDriverBitmap(FALSE, FALSE, TRUE), FALSE);
    ok_int(EngpSurfaceIsDriverBitmap(TRUE, TRUE, TRUE), FALSE);
    ok_int(EngpSurfaceIsDriverBitmap(TRUE, FALSE, FALSE), FALSE);
}

START_TEST(DeviceBitmapPolicy)
{
    TestHookFilter();
    TestLevelFeatures();
    TestDeviceBitmapRequest();
}
