/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the ATL modules during the construction of global objects
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <wingdi.h>

class CGlobalObject
{
public:
    HINSTANCE m_hInstance;
    HINSTANCE m_hResource;
    UINT m_cbComModule;
    LONG m_lWinModuleLock;
    HBITMAP m_hBitmap;

    CGlobalObject()
        : m_hInstance(_AtlBaseModule.GetModuleInstance())
        , m_hResource(_AtlBaseModule.GetResourceInstance())
        , m_cbComModule(_AtlComModule.cbSize)
        , m_lWinModuleLock(_AtlWinModule.m_csWindowCreate.m_sec.LockCount)
        , m_hBitmap(LoadBitmapW(_AtlBaseModule.GetModuleInstance(), MAKEINTRESOURCEW(IDB_ANT)))
    {
    }
};

static CGlobalObject s_Object;

START_TEST(AtlBaseModule)
{
    HINSTANCE hModule = GetModuleHandleW(NULL);

    ok(s_Object.m_hInstance == hModule, "Expected instance %p, got %p\n", hModule, s_Object.m_hInstance);
    ok(s_Object.m_hResource == hModule, "Expected resource instance %p, got %p\n", hModule, s_Object.m_hResource);
    ok(s_Object.m_cbComModule == sizeof(_ATL_COM_MODULE), "Got COM module size %u\n", s_Object.m_cbComModule);
    ok(s_Object.m_lWinModuleLock == -1, "Got window module lock count %ld\n", s_Object.m_lWinModuleLock);
    ok(s_Object.m_hBitmap != NULL, "Expected a bitmap\n");
    DeleteObject(s_Object.m_hBitmap);
}
