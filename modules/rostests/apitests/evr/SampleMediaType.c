/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests samples that carry a media type on the EVR filter
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#define CONST_VTABLE

#include <apitest.h>
#include <dshow.h>
#include <d3d9.h>
#include <evr.h>

static HRESULT WINAPI pin_QueryInterface(IPin *iface, REFIID riid, void **out)
{
    if (IsEqualGUID(riid, &IID_IUnknown) || IsEqualGUID(riid, &IID_IPin))
    {
        *out = iface;
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI pin_AddRef(IPin *iface) { return 2; }
static ULONG WINAPI pin_Release(IPin *iface) { return 1; }
static HRESULT WINAPI pin_Connect(IPin *iface, IPin *peer, const AM_MEDIA_TYPE *mt) { return E_NOTIMPL; }
static HRESULT WINAPI pin_ReceiveConnection(IPin *iface, IPin *peer, const AM_MEDIA_TYPE *mt) { return E_NOTIMPL; }
static HRESULT WINAPI pin_Disconnect(IPin *iface) { return S_OK; }
static HRESULT WINAPI pin_ConnectedTo(IPin *iface, IPin **peer) { return E_NOTIMPL; }
static HRESULT WINAPI pin_ConnectionMediaType(IPin *iface, AM_MEDIA_TYPE *mt) { return E_NOTIMPL; }

static HRESULT WINAPI pin_QueryPinInfo(IPin *iface, PIN_INFO *info)
{
    info->pFilter = NULL;
    info->dir = PINDIR_OUTPUT;
    lstrcpyW(info->achName, L"Output");
    return S_OK;
}

static HRESULT WINAPI pin_QueryDirection(IPin *iface, PIN_DIRECTION *dir)
{
    *dir = PINDIR_OUTPUT;
    return S_OK;
}

static HRESULT WINAPI pin_QueryId(IPin *iface, WCHAR **id) { return E_NOTIMPL; }
static HRESULT WINAPI pin_QueryAccept(IPin *iface, const AM_MEDIA_TYPE *mt) { return S_OK; }
static HRESULT WINAPI pin_EnumMediaTypes(IPin *iface, IEnumMediaTypes **types) { return E_NOTIMPL; }
static HRESULT WINAPI pin_QueryInternalConnections(IPin *iface, IPin **pins, ULONG *count) { return E_NOTIMPL; }
static HRESULT WINAPI pin_EndOfStream(IPin *iface) { return S_OK; }
static HRESULT WINAPI pin_BeginFlush(IPin *iface) { return S_OK; }
static HRESULT WINAPI pin_EndFlush(IPin *iface) { return S_OK; }
static HRESULT WINAPI pin_NewSegment(IPin *iface, REFERENCE_TIME start, REFERENCE_TIME stop, double rate) { return S_OK; }

static const IPinVtbl pin_vtbl =
{
    pin_QueryInterface, pin_AddRef, pin_Release, pin_Connect, pin_ReceiveConnection, pin_Disconnect,
    pin_ConnectedTo, pin_ConnectionMediaType, pin_QueryPinInfo, pin_QueryDirection, pin_QueryId,
    pin_QueryAccept, pin_EnumMediaTypes, pin_QueryInternalConnections, pin_EndOfStream, pin_BeginFlush,
    pin_EndFlush, pin_NewSegment,
};

static IPin SourcePin = { &pin_vtbl };

struct call
{
    IBaseFilter *filter;
    IMemInputPin *input;
    IMediaSample *sample;
    FILTER_STATE state;
    HRESULT hr;
};

static DWORD WINAPI state_thread(void *arg)
{
    struct call *call = arg;

    call->hr = IBaseFilter_GetState(call->filter, INFINITE, &call->state);
    return 0;
}

static DWORD WINAPI run_thread(void *arg)
{
    struct call *call = arg;

    call->hr = IBaseFilter_Run(call->filter, 0);
    return 0;
}

static DWORD WINAPI receive_thread(void *arg)
{
    struct call *call = arg;

    call->hr = IMemInputPin_Receive(call->input, call->sample);
    return 0;
}

/* Waits for a thread while this thread's window keeps getting its messages. */
static BOOL wait_thread(HANDLE thread, DWORD timeout)
{
    DWORD start = GetTickCount(), elapsed = 0, ret;
    MSG msg;

    while (elapsed < timeout)
    {
        ret = MsgWaitForMultipleObjects(1, &thread, FALSE, timeout - elapsed, QS_ALLINPUT);
        if (ret == WAIT_OBJECT_0)
            return TRUE;
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&msg);
        elapsed = GetTickCount() - start;
    }
    return FALSE;
}

static void init_type(AM_MEDIA_TYPE *mt, VIDEOINFOHEADER *format, LONG size)
{
    memset(mt, 0, sizeof(*mt));
    memset(format, 0, sizeof(*format));
    format->bmiHeader.biSize = sizeof(format->bmiHeader);
    format->bmiHeader.biWidth = size;
    format->bmiHeader.biHeight = size;
    format->bmiHeader.biPlanes = 1;
    format->bmiHeader.biBitCount = 32;
    format->bmiHeader.biCompression = BI_RGB;
    format->bmiHeader.biSizeImage = size * size * 4;
    mt->majortype = MEDIATYPE_Video;
    mt->subtype = MEDIASUBTYPE_RGB32;
    mt->bFixedSizeSamples = TRUE;
    mt->lSampleSize = format->bmiHeader.biSizeImage;
    mt->formattype = FORMAT_VideoInfo;
    mt->cbFormat = sizeof(*format);
    mt->pbFormat = (BYTE *)format;
}

static void send_sample(IMemInputPin *input, IMemAllocator *allocator, const AM_MEDIA_TYPE *mt,
                        HRESULT expect, int line)
{
    struct call receive = { NULL, input };
    HANDLE thread;
    HRESULT hr;

    hr = IMemAllocator_GetBuffer(allocator, &receive.sample, NULL, NULL, 0);
    ok_(__FILE__, line)(hr == S_OK, "GetBuffer returned %#lx\n", hr);
    if (FAILED(hr))
        return;
    hr = IMediaSample_SetMediaType(receive.sample, (AM_MEDIA_TYPE *)mt);
    ok_(__FILE__, line)(hr == S_OK, "SetMediaType returned %#lx\n", hr);
    thread = CreateThread(NULL, 0, receive_thread, &receive, 0, NULL);
    ok_(__FILE__, line)(wait_thread(thread, 5000), "Receive did not return\n");
    ok_(__FILE__, line)(receive.hr == expect, "Receive returned %#lx, expected %#lx\n", receive.hr, expect);
    CloseHandle(thread);
    IMediaSample_Release(receive.sample);
}

static void check_video_size(IMFVideoDisplayControl *control, LONG expect, int line)
{
    SIZE size = { 0 };
    HRESULT hr;

    hr = IMFVideoDisplayControl_GetNativeVideoSize(control, &size, NULL);
    ok_(__FILE__, line)(hr == S_OK, "GetNativeVideoSize returned %#lx\n", hr);
    ok_(__FILE__, line)(size.cx == expect && size.cy == expect, "video size %ld x %ld, expected %ld\n",
                        size.cx, size.cy, expect);
}

static void test_samples(IBaseFilter *filter, IPin *sink, IMemInputPin *input, IMemAllocator *allocator,
                         IMFVideoDisplayControl *control)
{
    struct call state = { filter }, run = { filter }, receive = { NULL, input };
    VIDEOINFOHEADER format, small_format;
    AM_MEDIA_TYPE mt, small_mt;
    HANDLE threads[3];
    HRESULT hr;

    init_type(&mt, &format, 64);
    init_type(&small_mt, &small_format, 32);

    hr = IBaseFilter_Pause(filter);
    ok(hr == S_FALSE, "Pause returned %#lx\n", hr);

    /* One thread waits for the pause while another one delivers a sample with a type. */
    threads[0] = CreateThread(NULL, 0, state_thread, &state, 0, NULL);
    ok(!wait_thread(threads[0], 200), "GetState did not wait for a sample\n");
    hr = IMemAllocator_GetBuffer(allocator, &receive.sample, NULL, NULL, 0);
    ok(hr == S_OK, "GetBuffer returned %#lx\n", hr);
    hr = IMediaSample_SetMediaType(receive.sample, &mt);
    ok(hr == S_OK, "SetMediaType returned %#lx\n", hr);
    threads[1] = CreateThread(NULL, 0, receive_thread, &receive, 0, NULL);
    wait_thread(threads[1], 200);
    check_video_size(control, 64, __LINE__);

    threads[2] = CreateThread(NULL, 0, run_thread, &run, 0, NULL);
    ok(wait_thread(threads[2], 5000), "Run did not return\n");
    ok(wait_thread(threads[1], 5000), "Receive did not return\n");
    if (!wait_thread(threads[0], 5000))
    {
        ok(FALSE, "GetState did not return\n");
        ExitProcess(1);
    }
    ok(SUCCEEDED(run.hr), "Run returned %#lx\n", run.hr);
    ok(receive.hr == S_OK, "Receive returned %#lx\n", receive.hr);
    ok(state.hr == S_OK, "GetState returned %#lx\n", state.hr);
    IMediaSample_Release(receive.sample);
    CloseHandle(threads[0]);
    CloseHandle(threads[1]);
    CloseHandle(threads[2]);

    hr = IPin_QueryAccept(sink, &small_mt);
    ok(hr == S_OK, "QueryAccept returned %#lx\n", hr);
    check_video_size(control, 64, __LINE__);

    /* The same type changes nothing, another one switches the renderer. */
    send_sample(input, allocator, &mt, S_OK, __LINE__);
    check_video_size(control, 64, __LINE__);
    send_sample(input, allocator, &small_mt, S_OK, __LINE__);
    check_video_size(control, 32, __LINE__);
    send_sample(input, allocator, NULL, S_OK, __LINE__);
    check_video_size(control, 32, __LINE__);
    send_sample(input, allocator, &mt, S_OK, __LINE__);
    check_video_size(control, 64, __LINE__);

    small_mt.subtype = MEDIASUBTYPE_MPEG1Payload;
    send_sample(input, allocator, &small_mt, VFW_E_INVALIDMEDIATYPE, __LINE__);
    check_video_size(control, 64, __LINE__);

    hr = IBaseFilter_Stop(filter);
    ok(hr == S_OK, "Stop returned %#lx\n", hr);
}

START_TEST(SampleMediaType)
{
    ALLOCATOR_PROPERTIES request = { 2, 64 * 64 * 4, 1, 0 }, actual;
    IMFVideoDisplayControl *control = NULL;
    IMemAllocator *allocator = NULL;
    IMFGetService *service = NULL;
    IMemInputPin *input = NULL;
    IBaseFilter *filter = NULL;
    IEnumPins *pins = NULL;
    VIDEOINFOHEADER format;
    AM_MEDIA_TYPE mt;
    IPin *sink = NULL;
    HWND window;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(hr == S_OK, "CoInitializeEx returned %#lx\n", hr);
    window = CreateWindowW(L"static", L"evr", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 200, 200, NULL, NULL, NULL, NULL);
    ok(window != NULL, "no window\n");

    hr = CoCreateInstance(&CLSID_EnhancedVideoRenderer, NULL, CLSCTX_INPROC_SERVER, &IID_IBaseFilter, (void **)&filter);
    ok(hr == S_OK, "CoCreateInstance(EVR) returned %#lx\n", hr);
    if (FAILED(hr))
        goto done;
    hr = IBaseFilter_QueryInterface(filter, &IID_IMFGetService, (void **)&service);
    ok(hr == S_OK, "QueryInterface(IMFGetService) returned %#lx\n", hr);
    hr = IMFGetService_GetService(service, &MR_VIDEO_RENDER_SERVICE, &IID_IMFVideoDisplayControl, (void **)&control);
    ok(hr == S_OK, "GetService(IMFVideoDisplayControl) returned %#lx\n", hr);
    IMFGetService_Release(service);
    if (!control)
        goto done;
    hr = IMFVideoDisplayControl_SetVideoWindow(control, window);
    ok(hr == S_OK, "SetVideoWindow returned %#lx\n", hr);

    hr = IBaseFilter_EnumPins(filter, &pins);
    ok(hr == S_OK, "EnumPins returned %#lx\n", hr);
    IEnumPins_Next(pins, 1, &sink, NULL);
    IEnumPins_Release(pins);
    hr = IPin_QueryInterface(sink, &IID_IMemInputPin, (void **)&input);
    ok(hr == S_OK, "QueryInterface(IMemInputPin) returned %#lx\n", hr);

    init_type(&mt, &format, 64);
    hr = IPin_ReceiveConnection(sink, &SourcePin, &mt);
    if (FAILED(hr))
    {
        skip("ReceiveConnection returned %#lx, no Direct3D 9 device\n", hr);
        goto done;
    }

    /* Windows only takes samples from the renderer's own allocator. */
    hr = IMemInputPin_GetAllocator(input, &allocator);
    ok(hr == S_OK, "GetAllocator returned %#lx\n", hr);
    hr = IMemAllocator_SetProperties(allocator, &request, &actual);
    ok(hr == S_OK, "SetProperties returned %#lx\n", hr);
    hr = IMemInputPin_NotifyAllocator(input, allocator, FALSE);
    ok(hr == S_OK, "NotifyAllocator returned %#lx\n", hr);
    hr = IMemAllocator_Commit(allocator);
    ok(hr == S_OK, "Commit returned %#lx\n", hr);

    test_samples(filter, sink, input, allocator, control);

    IMemAllocator_Decommit(allocator);
    IPin_Disconnect(sink);
    IMemAllocator_Release(allocator);

done:
    if (input)
        IMemInputPin_Release(input);
    if (sink)
        IPin_Release(sink);
    if (control)
        IMFVideoDisplayControl_Release(control);
    if (filter)
        IBaseFilter_Release(filter);
    DestroyWindow(window);
    CoUninitialize();
}
