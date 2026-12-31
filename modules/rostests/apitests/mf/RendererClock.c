/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the video renderer keeps asking for samples when its clock is paused, moved and stopped
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mferror.h>
#include <evr.h>
#include <d3d9.h>

#define FRAME_SIZE 64
#define FRAME_TIME 400000
#define ALLOCATED_FRAMES 6
#define STOP_ROUNDS 40
#define START_POSITION 100000000

typedef struct
{
    const char *Name;
    BOOL Pause;
    LONGLONG Position;
} CHANGE_TEST;

static const CHANGE_TEST Tests[] =
{
    { "Pause", TRUE, PRESENTATION_CURRENT_POSITION },
    { "Pause and go back", TRUE, 10000000 },
    { "Pause and go ahead", TRUE, 500000000 },
    { "Go back", FALSE, 10000000 },
    { "Go ahead", FALSE, 500000000 },
};

typedef struct
{
    HWND Window;
    IMFActivate *Activate;
    IMFMediaSink *Sink;
    IMFStreamSink *Stream;
    IMFVideoSampleAllocator *Allocator;
    IMFPresentationClock *Clock;
    /* Requests that no sample was delivered for yet. */
    UINT Requests;
    LONGLONG NextTime;
    BOOL Started;
    BOOL Paused;
    BOOL Stopped;
    BOOL Marker;
} RENDERER;

static void PumpEvents(RENDERER *Renderer)
{
    IMFMediaEvent *Event;
    MediaEventType Type;
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);

    while (IMFStreamSink_GetEvent(Renderer->Stream, MF_EVENT_FLAG_NO_WAIT, &Event) == S_OK)
    {
        IMFMediaEvent_GetType(Event, &Type);
        switch (Type)
        {
            case MEStreamSinkRequestSample: Renderer->Requests++; break;
            case MEStreamSinkStarted: Renderer->Started = TRUE; break;
            case MEStreamSinkPaused: Renderer->Paused = TRUE; break;
            case MEStreamSinkStopped: Renderer->Stopped = TRUE; break;
            case MEStreamSinkMarker: Renderer->Marker = TRUE; break;
            default: break;
        }
        IMFMediaEvent_Release(Event);
    }
}

static BOOL WaitForFlag(RENDERER *Renderer, BOOL *Flag)
{
    UINT i;

    for (i = 0; i < 300 && !*Flag; i++)
    {
        PumpEvents(Renderer);
        if (!*Flag)
            Sleep(10);
    }
    return *Flag;
}

static void PaintFrame(IMFSample *Sample)
{
    IDirect3DSurface9 *Surface;
    IDirect3DDevice9 *Device;
    IMFMediaBuffer *Buffer;
    HRESULT hr;

    hr = IMFSample_GetBufferByIndex(Sample, 0, &Buffer);
    ok(hr == S_OK, "GetBufferByIndex returned 0x%lx\n", hr);
    hr = MFGetService((IUnknown *)Buffer, &MR_BUFFER_SERVICE, &IID_IDirect3DSurface9, (void **)&Surface);
    ok(hr == S_OK, "MFGetService returned 0x%lx\n", hr);
    if (hr == S_OK)
    {
        IDirect3DSurface9_GetDevice(Surface, &Device);
        hr = IDirect3DDevice9_ColorFill(Device, Surface, NULL, D3DCOLOR_XRGB(0, 255, 0));
        ok(hr == S_OK, "ColorFill returned 0x%lx\n", hr);
        IDirect3DDevice9_Release(Device);
        IDirect3DSurface9_Release(Surface);
    }
    IMFMediaBuffer_Release(Buffer);
}

/* The renderer may leave out a few colors at the ends of the range. */
static BOOL IsGreenNow(RENDERER *Renderer, int X, int Y)
{
    POINT Point = { X, Y };
    COLORREF Color;
    HDC hdc;

    ClientToScreen(Renderer->Window, &Point);
    hdc = GetDC(NULL);
    Color = GetPixel(hdc, Point.x, Point.y);
    ReleaseDC(NULL, hdc);
    return Color != CLR_INVALID && GetGValue(Color) > 200 && GetRValue(Color) < 40 && GetBValue(Color) < 40;
}

/* The picture keeps its shape, so points near the edges can be in the black bars. */
static BOOL IsGreenAt(RENDERER *Renderer, int X, int Y)
{
    UINT i;

    for (i = 0; i < 100; i++)
    {
        PumpEvents(Renderer);
        if (IsGreenNow(Renderer, X, Y))
            return TRUE;
        Sleep(10);
    }
    return FALSE;
}

static void EraseWindow(RENDERER *Renderer)
{
    InvalidateRect(Renderer->Window, NULL, TRUE);
    UpdateWindow(Renderer->Window);
    GdiFlush();
}

/* Answer one request with the next frame. */
static HRESULT DeliverFrame(RENDERER *Renderer)
{
    IMFSample *Sample;
    HRESULT hr;

    hr = IMFVideoSampleAllocator_AllocateSample(Renderer->Allocator, &Sample);
    if (FAILED(hr))
        return hr;

    PaintFrame(Sample);
    IMFSample_SetSampleTime(Sample, Renderer->NextTime);
    IMFSample_SetSampleDuration(Sample, FRAME_TIME);
    hr = IMFStreamSink_ProcessSample(Renderer->Stream, Sample);
    IMFSample_Release(Sample);
    if (SUCCEEDED(hr))
    {
        Renderer->Requests--;
        Renderer->NextTime += FRAME_TIME;
    }
    return hr;
}

/* Deliver what is asked for until so many frames went out. Returns how many did. */
static UINT DeliverFrames(RENDERER *Renderer, UINT Count, UINT Timeout)
{
    DWORD Start = GetTickCount();
    UINT Delivered = 0;

    while (Delivered < Count && GetTickCount() - Start < Timeout)
    {
        PumpEvents(Renderer);
        if (Renderer->Requests && DeliverFrame(Renderer) == S_OK)
            Delivered++;
        else
            Sleep(5);
    }
    return Delivered;
}

static BOOL CreateRenderer(RENDERER *Renderer)
{
    IMFPresentationTimeSource *TimeSource;
    IMFMediaTypeHandler *Handler;
    IMFMediaType *Type;
    HRESULT hr;

    ZeroMemory(Renderer, sizeof(*Renderer));
    Renderer->Window = CreateWindowExW(WS_EX_TOPMOST, L"static", L"RendererClock", WS_POPUP | WS_VISIBLE, 0, 0, 200, 200, NULL, NULL, NULL, NULL);

    hr = MFCreateVideoRendererActivate(Renderer->Window, &Renderer->Activate);
    ok(hr == S_OK, "MFCreateVideoRendererActivate returned 0x%lx\n", hr);
    if (FAILED(hr))
        return FALSE;

    hr = IMFActivate_ActivateObject(Renderer->Activate, &IID_IMFMediaSink, (void **)&Renderer->Sink);
    if (FAILED(hr))
    {
        skip("No video renderer here, 0x%lx\n", hr);
        return FALSE;
    }

    hr = IMFMediaSink_GetStreamSinkByIndex(Renderer->Sink, 0, &Renderer->Stream);
    ok(hr == S_OK, "GetStreamSinkByIndex returned 0x%lx\n", hr);

    MFCreateMediaType(&Type);
    IMFMediaType_SetGUID(Type, &MF_MT_MAJOR_TYPE, &MFMediaType_Video);
    IMFMediaType_SetGUID(Type, &MF_MT_SUBTYPE, &MFVideoFormat_RGB32);
    IMFMediaType_SetUINT64(Type, &MF_MT_FRAME_SIZE, ((UINT64)FRAME_SIZE << 32) | FRAME_SIZE);
    IMFMediaType_SetUINT64(Type, &MF_MT_FRAME_RATE, ((UINT64)25 << 32) | 1);
    IMFMediaType_SetUINT32(Type, &MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
    IMFMediaType_SetUINT32(Type, &MF_MT_ALL_SAMPLES_INDEPENDENT, TRUE);
    IMFStreamSink_GetMediaTypeHandler(Renderer->Stream, &Handler);
    hr = IMFMediaTypeHandler_SetCurrentMediaType(Handler, Type);
    ok(hr == S_OK, "SetCurrentMediaType returned 0x%lx\n", hr);
    IMFMediaTypeHandler_Release(Handler);

    hr = MFGetService((IUnknown *)Renderer->Stream, &MR_VIDEO_ACCELERATION_SERVICE, &IID_IMFVideoSampleAllocator, (void **)&Renderer->Allocator);
    ok(hr == S_OK, "MFGetService returned 0x%lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IMFVideoSampleAllocator_InitializeSampleAllocator(Renderer->Allocator, ALLOCATED_FRAMES, Type);
        ok(hr == S_OK, "InitializeSampleAllocator returned 0x%lx\n", hr);
    }
    IMFMediaType_Release(Type);
    if (FAILED(hr))
        return FALSE;

    MFCreatePresentationClock(&Renderer->Clock);
    MFCreateSystemTimeSource(&TimeSource);
    IMFPresentationClock_SetTimeSource(Renderer->Clock, TimeSource);
    IMFPresentationTimeSource_Release(TimeSource);
    hr = IMFMediaSink_SetPresentationClock(Renderer->Sink, Renderer->Clock);
    ok(hr == S_OK, "SetPresentationClock returned 0x%lx\n", hr);
    return SUCCEEDED(hr);
}

static void DestroyRenderer(RENDERER *Renderer)
{
    if (Renderer->Clock)
    {
        IMFPresentationClock_Stop(Renderer->Clock);
        IMFMediaSink_SetPresentationClock(Renderer->Sink, NULL);
        IMFPresentationClock_Release(Renderer->Clock);
    }
    if (Renderer->Allocator)
    {
        IMFVideoSampleAllocator_UninitializeSampleAllocator(Renderer->Allocator);
        IMFVideoSampleAllocator_Release(Renderer->Allocator);
    }
    if (Renderer->Stream)
        IMFStreamSink_Release(Renderer->Stream);
    if (Renderer->Activate)
        IMFActivate_ShutdownObject(Renderer->Activate);
    if (Renderer->Sink)
        IMFMediaSink_Release(Renderer->Sink);
    if (Renderer->Activate)
        IMFActivate_Release(Renderer->Activate);
    DestroyWindow(Renderer->Window);
}

static void TestChange(const CHANGE_TEST *Test)
{
    PROPVARIANT Context;
    RENDERER Renderer;
    UINT Count, Extra;
    HRESULT hr;

    if (CreateRenderer(&Renderer))
    {
        Renderer.NextTime = START_POSITION;
        hr = IMFPresentationClock_Start(Renderer.Clock, START_POSITION);
        ok(hr == S_OK, "Start returned 0x%lx\n", hr);
        Count = DeliverFrames(&Renderer, 10, 3000);
        ok(Count == 10, "%s: %u frames went out at first\n", Test->Name, Count);
        ok(Renderer.Started, "%s: not started\n", Test->Name);

        /* A frame that was asked for before the pause may arrive during it. */
        for (Count = 0; !Renderer.Requests && Count < 300; Count++)
        {
            Sleep(10);
            PumpEvents(&Renderer);
        }
        ok(Renderer.Requests != 0, "%s: no request\n", Test->Name);
        if (Test->Pause)
        {
            hr = IMFPresentationClock_Pause(Renderer.Clock);
            ok(hr == S_OK, "Pause returned 0x%lx\n", hr);
            ok(WaitForFlag(&Renderer, &Renderer.Paused), "%s: not paused\n", Test->Name);
            Count = DeliverFrames(&Renderer, 20, 500);
            ok(Count >= 1 && Count < 20, "%s: %u frames went out during the pause\n", Test->Name, Count);
            trace("%s: %u frames went out during the pause, %u requests left\n", Test->Name, Count, Renderer.Requests);
        }
        else
        {
            /* Let the renderer have all it takes, so that it has frames for later and asks for nothing. */
            for (Count = 0; Renderer.Requests && Count < 20; Count++)
            {
                hr = DeliverFrame(&Renderer);
                ok(hr == S_OK, "%s: ProcessSample returned 0x%lx\n", Test->Name, hr);
                if (FAILED(hr))
                    break;
                PumpEvents(&Renderer);
            }
        }

        if (Test->Position != PRESENTATION_CURRENT_POSITION)
        {
            hr = IMFStreamSink_Flush(Renderer.Stream);
            ok(hr == S_OK, "%s: Flush returned 0x%lx\n", Test->Name, hr);
            Renderer.NextTime = Test->Position;
        }
        Renderer.Started = FALSE;
        hr = IMFPresentationClock_Start(Renderer.Clock, Test->Position);
        ok(hr == S_OK, "Start returned 0x%lx\n", hr);
        if (Test->Pause)
            ok(WaitForFlag(&Renderer, &Renderer.Started), "%s: not started again\n", Test->Name);

        /* No old frame may hold up the new ones: these are 800 ms. */
        Count = DeliverFrames(&Renderer, 20, 2000);
        ok(Count == 20, "%s: %u frames went out afterwards\n", Test->Name, Count);

        /* And they are still shown at their time. */
        Extra = DeliverFrames(&Renderer, 50, 400);
        ok(Extra >= 5 && Extra <= 20, "%s: %u frames went out in 400 ms\n", Test->Name, Extra);

        PropVariantInit(&Context);
        hr = IMFStreamSink_PlaceMarker(Renderer.Stream, MFSTREAMSINK_MARKER_ENDOFSEGMENT, NULL, &Context);
        ok(hr == S_OK, "PlaceMarker returned 0x%lx\n", hr);
        ok(WaitForFlag(&Renderer, &Renderer.Marker), "%s: no marker\n", Test->Name);
    }
    DestroyRenderer(&Renderer);
}

/* Another picture size, while the renderer holds frames of the old one. */
static void TestResize(void)
{
    MFVideoNormalizedRect Source = { 0.0f, 0.0f, 1.0f, 1.0f };
    IMFVideoDisplayControl *Control;
    RECT Destination = { 0 };
    RENDERER Renderer;
    MFTIME Time = 0;
    UINT i, Count;
    HRESULT hr;

    if (CreateRenderer(&Renderer))
    {
        hr = MFGetService((IUnknown *)Renderer.Sink, &MR_VIDEO_RENDER_SERVICE, &IID_IMFVideoDisplayControl, (void **)&Control);
        ok(hr == S_OK, "MFGetService returned 0x%lx\n", hr);
        if (hr == S_OK)
        {
            hr = IMFPresentationClock_Start(Renderer.Clock, 0);
            ok(hr == S_OK, "Start returned 0x%lx\n", hr);
            for (i = 0; i < 4; i++)
            {
                Count = DeliverFrames(&Renderer, 10, 3000);
                ok(Count == 10, "%u frames went out after %u changes of the size\n", Count, i);
                Destination.right = 50 + 20 * i;
                Destination.bottom = 40 + 20 * i;
                hr = IMFVideoDisplayControl_SetVideoPosition(Control, &Source, &Destination);
                ok(hr == S_OK, "SetVideoPosition returned 0x%lx\n", hr);
            }
            /* Take away what other windows left on the screen. */
            EraseWindow(&Renderer);
            Count = DeliverFrames(&Renderer, 10, 3000);
            ok(Count == 10, "%u frames went out at the end\n", Count);
            ok(IsGreenAt(&Renderer, 95, 90), "No picture at the last size\n");
            ok(!IsGreenNow(&Renderer, 115, 50), "The picture is wider than the last size\n");

            /* Frames are shown at their time, and none are left out to make room for the new size. */
            hr = IMFPresentationClock_GetTime(Renderer.Clock, &Time);
            ok(hr == S_OK, "GetTime returned 0x%lx\n", hr);
            ok(Renderer.NextTime - Time < 15 * FRAME_TIME, "%ld ms ahead of the clock\n", (long)((Renderer.NextTime - Time) / 10000));

            /* No more frames come in during a pause, so the last one has to be shown again. */
            hr = IMFPresentationClock_Pause(Renderer.Clock);
            ok(hr == S_OK, "Pause returned 0x%lx\n", hr);
            ok(WaitForFlag(&Renderer, &Renderer.Paused), "Not paused\n");
            EraseWindow(&Renderer);
            ok(!IsGreenNow(&Renderer, 160, 85), "The window was not erased\n");
            Destination.right = 180;
            Destination.bottom = 170;
            hr = IMFVideoDisplayControl_SetVideoPosition(Control, &Source, &Destination);
            ok(hr == S_OK, "SetVideoPosition returned 0x%lx\n", hr);
            ok(IsGreenAt(&Renderer, 160, 85), "No picture at the size set during the pause\n");

            EraseWindow(&Renderer);
            ok(!IsGreenNow(&Renderer, 160, 85), "The window was not erased\n");
            hr = IMFVideoDisplayControl_RepaintVideo(Control);
            ok(hr == S_OK, "RepaintVideo returned 0x%lx\n", hr);
            ok(IsGreenAt(&Renderer, 160, 85), "No picture after RepaintVideo\n");
            IMFVideoDisplayControl_Release(Control);
        }
    }
    DestroyRenderer(&Renderer);
}

/* Frames come in on another thread than the one that stops the clock. */
static DWORD WINAPI StopThread(void *Parameter)
{
    RENDERER *Renderer = Parameter;
    UINT i;

    for (i = 0; i < STOP_ROUNDS; i++)
    {
        IMFPresentationClock_Start(Renderer->Clock, 0);
        Sleep(20 + i % 7);
        IMFPresentationClock_Stop(Renderer->Clock);
    }
    return 0;
}

static void TestStopWhileDelivering(void)
{
    RENDERER *Renderer;
    HANDLE Thread;
    DWORD Wait, Start;

    /* Not on the stack, as a thread that hangs still uses it. */
    Renderer = HeapAlloc(GetProcessHeap(), 0, sizeof(*Renderer));
    if (!CreateRenderer(Renderer))
    {
        DestroyRenderer(Renderer);
        HeapFree(GetProcessHeap(), 0, Renderer);
        return;
    }

    Thread = CreateThread(NULL, 0, StopThread, Renderer, 0, NULL);
    Start = GetTickCount();
    do
    {
        Renderer->NextTime = 0;
        DeliverFrames(Renderer, 5, 20);
        Wait = WaitForSingleObject(Thread, 0);
    } while (Wait == WAIT_TIMEOUT && GetTickCount() - Start < 20000);

    ok(Wait == WAIT_OBJECT_0, "The clock could not be stopped\n");
    CloseHandle(Thread);
    if (Wait == WAIT_OBJECT_0)
    {
        DestroyRenderer(Renderer);
        HeapFree(GetProcessHeap(), 0, Renderer);
    }
}

START_TEST(RendererClock)
{
    HRESULT hr;
    UINT i;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    hr = MFStartup(MF_VERSION, MFSTARTUP_FULL);
    ok(hr == S_OK, "MFStartup returned 0x%lx\n", hr);
    if (FAILED(hr))
        return;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
        TestChange(&Tests[i]);
    TestResize();
    TestStopWhileDelivering();

    MFShutdown();
    CoUninitialize();
}
