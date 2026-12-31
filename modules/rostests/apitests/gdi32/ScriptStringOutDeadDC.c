/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests ScriptStringOut when the DC of the analysis no longer exists
 */

#include <apitest.h>
#include <wingdi.h>
#include <winuser.h>
#include <usp10.h>

static void Test_Layout(DWORD Layout)
{
    static const WCHAR Text[] = L"Text";
    SCRIPT_STRING_ANALYSIS Analysis = NULL;
    RECT Rect = { 0, 0, 50, 20 };
    HRESULT Result;
    HDC hDC;

    hDC = CreateCompatibleDC(NULL);
    SetLayout(hDC, Layout);
    Result = ScriptStringAnalyse(hDC, Text, 4, 22, -1, SSA_GLYPHS | SSA_FALLBACK, 0,
                                 NULL, NULL, NULL, NULL, NULL, &Analysis);
    ok(Result == S_OK, "ScriptStringAnalyse returned 0x%lx\n", Result);
    if (Result != S_OK)
    {
        DeleteDC(hDC);
        return;
    }

    Result = ScriptStringOut(Analysis, 3, 0, 0, &Rect, 0, 0, FALSE);
    ok(Result == S_OK, "layout %lu: result 0x%lx\n", Layout, Result);
    ok(GetLayout(hDC) == Layout, "layout %lu became %lu\n", Layout, GetLayout(hDC));

    DeleteDC(hDC);
    Result = ScriptStringOut(Analysis, 3, 0, 0, &Rect, 0, 0, FALSE);
    ok(FAILED(Result), "layout %lu: result 0x%lx without a DC\n", Layout, Result);
    trace("layout %lu: 0x%lx without a DC\n", Layout, Result);
    ScriptStringFree(&Analysis);
}

START_TEST(ScriptStringOutDeadDC)
{
    Test_Layout(0);
    Test_Layout(LAYOUT_RTL);
}
