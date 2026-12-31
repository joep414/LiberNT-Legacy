/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that the EVR's control interfaces can be used from another apartment
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#define CONST_VTABLE

#include <apitest.h>
#include <dshow.h>
#include <d3d9.h>
#include <mfidl.h>
#include <evr.h>

static const GUID iid_qualprop = {0x1bd0ecb0, 0xf8e2, 0x11ce, {0xaa, 0xc6, 0x00, 0x20, 0xaf, 0x0b, 0x99, 0xa3}};

struct entry
{
    const char *name;
    const IID *iid;
    IUnknown *object;
    DWORD cookie;
};

static struct entry entries[] =
{
    { "IMFGetService", &IID_IMFGetService, NULL, 0 },
    { "IMFVideoDisplayControl", &IID_IMFVideoDisplayControl, NULL, 0 },
    { "IQualProp", &iid_qualprop, NULL, 0 },
};

struct apartment
{
    const char *name;
    DWORD flags;
};

static void check_service(IUnknown *unk)
{
    IMFVideoDisplayControl *control = NULL;
    HRESULT hr;

    hr = IMFGetService_GetService((IMFGetService *)unk, &MR_VIDEO_RENDER_SERVICE,
                                  &IID_IMFVideoDisplayControl, (void **)&control);
    ok(hr == S_OK, "GetService returned 0x%lx\n", hr);
    if (hr == S_OK && control)
        IMFVideoDisplayControl_Release(control);
}

static void check_display_control(IUnknown *unk)
{
    SIZE video = { -1, -1 };
    HRESULT hr;

    hr = IMFVideoDisplayControl_GetNativeVideoSize((IMFVideoDisplayControl *)unk, &video, NULL);
    ok(hr == S_OK, "GetNativeVideoSize returned 0x%lx\n", hr);
    ok(video.cx == 0 && video.cy == 0, "Got size %ldx%ld\n", video.cx, video.cy);
}

static DWORD WINAPI apartment_thread(void *arg)
{
    const struct apartment *apartment = arg;
    IGlobalInterfaceTable *git;
    unsigned int i;
    HRESULT hr;

    hr = CoInitializeEx(NULL, apartment->flags);
    ok(hr == S_OK, "%s: CoInitializeEx returned 0x%lx\n", apartment->name, hr);
    hr = CoCreateInstance(&CLSID_StdGlobalInterfaceTable, NULL, CLSCTX_INPROC_SERVER,
                          &IID_IGlobalInterfaceTable, (void **)&git);
    ok(hr == S_OK, "%s: no global interface table, 0x%lx\n", apartment->name, hr);
    if (hr == S_OK)
    {
        for (i = 0; i < ARRAYSIZE(entries); i++)
        {
            IUnknown *unk = NULL;

            if (!entries[i].cookie)
                continue;
            hr = IGlobalInterfaceTable_GetInterfaceFromGlobal(git, entries[i].cookie,
                                                              entries[i].iid, (void **)&unk);
            ok(hr == S_OK, "%s: %s returned 0x%lx\n", apartment->name, entries[i].name, hr);
            if (hr != S_OK || !unk)
                continue;
            ok(unk != entries[i].object, "%s: %s is not a proxy\n", apartment->name, entries[i].name);
            if (entries[i].iid == &IID_IMFGetService)
                check_service(unk);
            else if (entries[i].iid == &IID_IMFVideoDisplayControl)
                check_display_control(unk);
            IUnknown_Release(unk);
        }
        IGlobalInterfaceTable_Release(git);
    }
    CoUninitialize();
    return 0;
}

START_TEST(InterfaceMarshal)
{
    static const struct apartment apartments[] =
    {
        { "MTA", COINIT_MULTITHREADED },
        { "other STA", COINIT_APARTMENTTHREADED },
    };
    IGlobalInterfaceTable *git = NULL;
    IMFGetService *service;
    IBaseFilter *filter;
    unsigned int i;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(hr == S_OK, "CoInitializeEx returned 0x%lx\n", hr);
    hr = CoCreateInstance(&CLSID_EnhancedVideoRenderer, NULL, CLSCTX_INPROC_SERVER,
                          &IID_IBaseFilter, (void **)&filter);
    if (hr != S_OK)
    {
        skip("No EVR filter, 0x%lx\n", hr);
        CoUninitialize();
        return;
    }

    hr = IBaseFilter_QueryInterface(filter, &IID_IMFGetService, (void **)&service);
    ok(hr == S_OK, "No IMFGetService, 0x%lx\n", hr);
    if (hr == S_OK)
    {
        entries[0].object = (IUnknown *)service;
        for (i = 1; i < ARRAYSIZE(entries); i++)
        {
            hr = IMFGetService_GetService(service, &MR_VIDEO_RENDER_SERVICE, entries[i].iid,
                                          (void **)&entries[i].object);
            ok(hr == S_OK, "%s: GetService returned 0x%lx\n", entries[i].name, hr);
        }
    }

    hr = CoCreateInstance(&CLSID_StdGlobalInterfaceTable, NULL, CLSCTX_INPROC_SERVER,
                          &IID_IGlobalInterfaceTable, (void **)&git);
    ok(hr == S_OK, "No global interface table, 0x%lx\n", hr);
    if (hr == S_OK)
    {
        for (i = 0; i < ARRAYSIZE(entries); i++)
        {
            if (!entries[i].object)
                continue;
            hr = IGlobalInterfaceTable_RegisterInterfaceInGlobal(git, entries[i].object, entries[i].iid,
                                                                 &entries[i].cookie);
            ok(hr == S_OK, "%s: register returned 0x%lx\n", entries[i].name, hr);
        }

        for (i = 0; i < ARRAYSIZE(apartments); i++)
        {
            HANDLE thread = CreateThread(NULL, 0, apartment_thread, (void *)&apartments[i], 0, NULL);
            DWORD start = GetTickCount(), wait = WAIT_TIMEOUT;

            ok(thread != NULL, "No thread, error %lu\n", GetLastError());
            if (!thread)
                continue;
            /* The calls arrive as messages, so this thread has to keep dispatching */
            while (wait != WAIT_OBJECT_0 && GetTickCount() - start < 10000)
            {
                MSG msg;

                wait = MsgWaitForMultipleObjects(1, &thread, FALSE, 500, QS_ALLINPUT);
                while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
                    DispatchMessageW(&msg);
            }
            ok(wait == WAIT_OBJECT_0, "%s: the thread did not finish\n", apartments[i].name);
            CloseHandle(thread);
        }

        for (i = 0; i < ARRAYSIZE(entries); i++)
        {
            if (entries[i].cookie)
                IGlobalInterfaceTable_RevokeInterfaceFromGlobal(git, entries[i].cookie);
        }
        IGlobalInterfaceTable_Release(git);
    }

    for (i = 0; i < ARRAYSIZE(entries); i++)
    {
        if (entries[i].object)
            IUnknown_Release(entries[i].object);
    }
    IBaseFilter_Release(filter);
    CoUninitialize();
}
