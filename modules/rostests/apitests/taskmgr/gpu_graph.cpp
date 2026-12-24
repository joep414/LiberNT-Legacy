/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     GPU node samples and the Task Manager engine graphs they drive
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "app.h"

static LONGLONG Clock;

static BOOL WINAPI SampleClock(LARGE_INTEGER *Value)
{
    Value->QuadPart = Clock;
    return TRUE;
}

#define QueryPerformanceCounter SampleClock
#include "gpu.cpp"
#undef QueryPerformanceCounter
#include "page_performance.cpp"
#include <apitest.h>
#undef S

SysSnapshot Data::g;

void App_SmpDiagGraphPaint(void)
{
}

static const DXGK_ENGINE_TYPE Types[] =
{
    DXGK_ENGINE_TYPE_3D, DXGK_ENGINE_TYPE_OTHER, DXGK_ENGINE_TYPE_VIDEO_DECODE,
    DXGK_ENGINE_TYPE_VIDEO_PROCESSING, DXGK_ENGINE_TYPE_COPY,
    DXGK_ENGINE_TYPE_COPY, DXGK_ENGINE_TYPE_VIDEO_PROCESSING
};
static LONGLONG Busy[ARRAYSIZE(Types)];
static int FailedNode = -1;
static BOOL MetadataUnavailable;

static NTSTATUS APIENTRY Metadata(const D3DKMT_QUERYADAPTERINFO *Query)
{
    D3DKMT_NODEMETADATA *Data = (D3DKMT_NODEMETADATA *)Query->pPrivateDriverData;

    if (MetadataUnavailable)
        return STATUS_NOT_SUPPORTED;
    if (Query->Type != KMTQAITYPE_NODEMETADATA || Query->PrivateDriverDataSize != sizeof(*Data) ||
        Data->NodeOrdinalAndAdapterIndex >= ARRAYSIZE(Types))
        return STATUS_INVALID_PARAMETER;
    Data->NodeData.EngineType = Types[Data->NodeOrdinalAndAdapterIndex];
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY Statistics(const D3DKMT_QUERYSTATISTICS *Query)
{
    ULONG Node = Query->QueryNode.NodeId;

    if (Query->Type != D3DKMT_QUERYSTATISTICS_NODE || Node >= ARRAYSIZE(Busy) || (int)Node == FailedNode)
        return STATUS_INVALID_PARAMETER;
    const_cast<D3DKMT_QUERYSTATISTICS *>(Query)->QueryResult.NodeInformation.GlobalInformation.RunningTime.QuadPart = Busy[Node];
    return STATUS_SUCCESS;
}

static void Sample(GpuSnapshot &Gpu, int Count)
{
    Clock += 10000000;
    CollectEngines(&Gpu, 1, Count);
}

static void CheckNodes(GpuSnapshot &Gpu)
{
    Sample(Gpu, ARRAYSIZE(Types));
    ok(!Gpu.hasUtilization, "First sample reported utilization\n");
    Busy[5] += 6000000;
    Busy[6] += 9000000;
    Sample(Gpu, ARRAYSIZE(Types));
    ok(Gpu.utilPct == 90, "Busiest engine %.2f%%\n", Gpu.utilPct);
    ok(Gpu.engines[4].history.Last() == 0 && Gpu.engines[3].history.Last() == 0, "Idle nodes gained work\n");
    ok(Gpu.engines[5].history.Last() == 60 && Gpu.engines[6].history.Last() == 90, "Lost the busy nodes' history\n");
    ok_int(Gpu.graphEngines[1], 5);
    ok_int(Gpu.graphEngines[3], 6);
    Sample(Gpu, ARRAYSIZE(Types));
    ok_int(Gpu.graphEngines[1], 5);
    ok_int(Gpu.graphEngines[3], 6);
    ok(Gpu.utilPct == 0 && Gpu.hasUtilization, "Idle sample not reported\n");

    FailedNode = 5;
    Busy[3] += 1000000;
    Sample(Gpu, ARRAYSIZE(Types));
    ok_int(Gpu.graphEngines[1], 4);
    ok_int(Gpu.graphEngines[3], 3);
    ok(!Gpu.engines[5].hasUtilization, "Failed query reported a value\n");
    FailedNode = -1;
    Busy[5] += 5000000;
    Sample(Gpu, ARRAYSIZE(Types));
    ok(!Gpu.engines[5].hasUtilization, "Counted across a failed query\n");
    Busy[4] += 1000000;
    Busy[5] += 2000000;
    Busy[6] = 0;
    Sample(Gpu, ARRAYSIZE(Types));
    ok(!Gpu.engines[6].hasUtilization, "Counted across a reset\n");
    ok_int(Gpu.graphEngines[1], 5);
    ok_int(Gpu.graphEngines[3], 3);
    ok(Gpu.utilPct == 20, "Copy nodes were added together, got %.2f%%\n", Gpu.utilPct);

    MetadataUnavailable = TRUE;
    Busy[5] += 1000000;
    Busy[3] += 2000000;
    Sample(Gpu, ARRAYSIZE(Types));
    ok_int(Gpu.engines[5].engineType, DXGK_ENGINE_TYPE_COPY);
    ok_int(Gpu.engines[3].engineType, DXGK_ENGINE_TYPE_VIDEO_PROCESSING);
    ok_int(Gpu.graphEngines[1], 5);
    ok_int(Gpu.graphEngines[3], 3);
    Sample(Gpu, 3);
    Sample(Gpu, ARRAYSIZE(Types));
    ok_int(Gpu.engines[5].history.count, 1);
    ok_int(Gpu.engines[3].history.count, 1);
    ok(!Gpu.engines[5].hasUtilization && !Gpu.engines[3].hasUtilization, "Reused a removed node's counter\n");
    ok_int(Gpu.engines[5].engineType, DXGK_ENGINE_TYPE_OTHER);
    MetadataUnavailable = FALSE;
    Sample(Gpu, ARRAYSIZE(Types));
    ok_int(Gpu.engines[5].engineType, DXGK_ENGINE_TYPE_COPY);
    ok_int(Gpu.engines[3].engineType, DXGK_ENGINE_TYPE_VIDEO_PROCESSING);

    Busy[5] += 3000000;
    Busy[6] += 4000000;
    Clock += 10000000;
    CollectAdapter(&Gpu, 1);
    ok_int(Gpu.engineCount, ARRAYSIZE(Types));
    ok(Gpu.engines[5].utilPct == 30 && Gpu.engines[6].utilPct == 40, "Lost working nodes on adapter query failure\n");
    Sample(Gpu, 0);
    ok_int(Gpu.engineCount, 0);
    ok_int(Gpu.engines[5].history.count, 0);
    ok_int(Gpu.engines[6].history.count, 0);
}

static void CheckGpuValues(GpuSnapshot &Gpu)
{
    PerformancePage Page;
    WCHAR Value[64];

    Data::g.gpuCount = 1;
    Page.TileValue(2, Value, ARRAYSIZE(Value));
    ok_wstr(Value, L"Not available");
    Gpu.hasUtilization = TRUE;
    Page.TileValue(2, Value, ARRAYSIZE(Value));
    ok_wstr(Value, L"0%");
    Gpu.hasTemperature = TRUE;
    Gpu.temperatureC = 42;
    Gpu.utilPct = 0.001;
    Page.TileValue(2, Value, ARRAYSIZE(Value));
    ok_wstr(Value, L"<0.1% (42 \u00B0C)");
    Gpu.hasTemperature = FALSE;
    Gpu.utilPct = 0.1;
    Page.TileValue(2, Value, ARRAYSIZE(Value));
    ok_wstr(Value, L"0.1%");
    Gpu.utilPct = 3.4;
    Page.TileValue(2, Value, ARRAYSIZE(Value));
    ok_wstr(Value, L"3.4%");
    Gpu.utilPct = 100;
    Page.TileValue(2, Value, ARRAYSIZE(Value));
    ok_wstr(Value, L"100%");
}

static BOOL PixelsChanged(const DWORD *Idle, const DWORD *Pixels, int Width, const RECT &Area)
{
    for (int Y = Area.top; Y < Area.bottom; Y++)
    {
        for (int X = Area.left; X < Area.right; X++)
        {
            int Offset = Y * Width + X;
            if ((Idle[Offset] ^ Pixels[Offset]) & 0x00ffffff)
                return TRUE;
        }
    }
    return FALSE;
}

static void CheckSmallSamples(GpuSnapshot &Gpu, int Dpi)
{
    const int Width = 610, Height = 210;
    static DWORD Idle[Width * Height];
    BITMAPINFO Info = {};
    Gdiplus::GdiplusStartupInput Input;
    ULONG_PTR Token;
    PerformancePage Page;
    RECT Area = { 0, 0, Width, Height };
    HDC Dc;
    HBITMAP Bitmap;
    HGDIOBJ Old;
    void *Pixels;

    g_app.dpi = Dpi;
    const int Gap = S(10), LabelHeight = S(16);
    const int CellWidth = (Width - Gap) / 2, CellHeight = (Height - Gap) / 2;
    if (Gdiplus::GdiplusStartup(&Token, &Input, NULL) != Gdiplus::Ok)
    {
        ok(0, "GDI+ startup failed\n");
        return;
    }
    Info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    Info.bmiHeader.biWidth = Width;
    Info.bmiHeader.biHeight = -Height;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Dc = CreateCompatibleDC(NULL);
    Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, &Pixels, NULL, 0);
    Old = Dc && Bitmap ? SelectObject(Dc, Bitmap) : NULL;
    ok(Old != NULL, "Cannot create graph surface\n");
    if (Old)
    {
        g_t.fSmall = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
        g_t.graph[GR_GPU] = RGB(90, 20, 180);
        ZeroMemory(&Gpu, sizeof(Gpu));
        for (int Pass = 0; Pass < 3; Pass++)
        {
            for (int i = 0; i < HIST_N; i++)
            {
                if (Pass == 1 || (Pass == 2 && i == HIST_N - 1))
                {
                    Busy[4] += 100;
                    Busy[3] += 150;
                }
                Sample(Gpu, 5);
            }
            PatBlt(Dc, 0, 0, Width, Height, WHITENESS);
            Page.PaintGpuEngines(Dc, Area, &Gpu);
            GdiFlush();
            if (!Pass)
            {
                CopyMemory(Idle, Pixels, sizeof(Idle));
                continue;
            }
            for (int Row = 0; Row < 2; Row++)
            {
                const GpuEngineSnapshot &Engine = Gpu.engines[Gpu.graphEngines[1 + 2 * Row]];
                int Top = Row * (CellHeight + Gap);
                RECT Label = { CellWidth + Gap, Top, Width, Top + LabelHeight };
                RECT Graph = { Label.left, Label.bottom, Width, Top + CellHeight };
                ok(Engine.utilPct > 0 && Engine.utilPct < 0.01, "%ls sample %.5f%%\n", Engine.name, Engine.utilPct);
                ok(PixelsChanged(Idle, (DWORD *)Pixels, Width, Label), "%ls labeled as zero at %d dpi, pass %d\n", Engine.name, Dpi, Pass);
                ok(PixelsChanged(Idle, (DWORD *)Pixels, Width, Graph), "%ls drawn as idle at %d dpi, pass %d\n", Engine.name, Dpi, Pass);
            }
        }
        SelectObject(Dc, Old);
    }
    if (Bitmap)
        DeleteObject(Bitmap);
    if (Dc)
        DeleteDC(Dc);
    Gdiplus::GdiplusShutdown(Token);
}

struct FAKE_ADAPTER
{
    BOOL Render, Display, Software;
};

static const FAKE_ADAPTER *Adapters;
static ULONG AdapterCount, OpenAdapters;

static NTSTATUS APIENTRY EnumFakeAdapters(D3DKMT_ENUMADAPTERS2 *Result)
{
    if (Result->NumAdapters < AdapterCount)
        return STATUS_BUFFER_TOO_SMALL;
    for (ULONG i = 0; i < AdapterCount; i++)
    {
        Result->pAdapters[i].hAdapter = i + 1;
        Result->pAdapters[i].AdapterLuid.LowPart = 100 + i;
    }
    Result->NumAdapters = AdapterCount;
    OpenAdapters += AdapterCount;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY CloseFakeAdapter(const D3DKMT_CLOSEADAPTER *Close)
{
    ok(Close->hAdapter && Close->hAdapter <= AdapterCount, "Closed adapter %u\n", Close->hAdapter);
    OpenAdapters--;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY FakeAdapterType(const D3DKMT_QUERYADAPTERINFO *Query)
{
    D3DKMT_ADAPTERTYPE *Type = (D3DKMT_ADAPTERTYPE *)Query->pPrivateDriverData;
    const FAKE_ADAPTER *Adapter;

    if (Query->Type != KMTQAITYPE_ADAPTERTYPE || Query->PrivateDriverDataSize != sizeof(*Type) ||
        !Query->hAdapter || Query->hAdapter > AdapterCount)
        return STATUS_INVALID_PARAMETER;
    Adapter = &Adapters[Query->hAdapter - 1];
    Type->Value = 0;
    Type->RenderSupported = Adapter->Render;
    Type->DisplaySupported = Adapter->Display;
    Type->SoftwareDevice = Adapter->Software;
    return STATUS_SUCCESS;
}

static void CheckList(const char *Name, const FAKE_ADAPTER *List, ULONG Count, int Expected, ULONG FirstLuid)
{
    Adapters = List;
    AdapterCount = Count;
    OpenAdapters = 0;
    Data::GpuTick();
    ok(Data::g.gpuCount == Expected, "%s: %d GPUs, expected %d\n", Name, Data::g.gpuCount, Expected);
    if (Expected && Data::g.gpuCount)
        ok(Data::g.gpus[0].luid.LowPart == FirstLuid, "%s: GPU 0 is adapter %lu, expected %lu\n",
           Name, Data::g.gpus[0].luid.LowPart, FirstLuid);
    ok(!OpenAdapters, "%s: %lu adapters left open\n", Name, OpenAdapters);
}

static void CheckListedAdapters(void)
{
    static const FAKE_ADAPTER Basic[] = { { FALSE, TRUE, FALSE }, { TRUE, FALSE, TRUE } };
    static const FAKE_ADAPTER BasicAndGpu[] = { { FALSE, TRUE, FALSE }, { TRUE, FALSE, TRUE }, { TRUE, TRUE, FALSE } };
    static const FAKE_ADAPTER RenderOnly[] = { { TRUE, FALSE, TRUE }, { TRUE, FALSE, FALSE } };

    pEnumAdapters2 = EnumFakeAdapters;
    pCloseAdapter = CloseFakeAdapter;
    pQueryAdapterInfo = FakeAdapterType;
    s_available = TRUE;
    CheckList("BasicDisplay and BasicRender", Basic, ARRAYSIZE(Basic), 0, 0);
    CheckList("BasicDisplay, BasicRender and a GPU", BasicAndGpu, ARRAYSIZE(BasicAndGpu), 1, 102);
    CheckList("BasicRender and a GPU without outputs", RenderOnly, ARRAYSIZE(RenderOnly), 1, 101);
}

START_TEST(gpu_graph)
{
    pQueryAdapterInfo = Metadata;
    pQueryStatistics = Statistics;
    s_qpcFrequency = 10000000;
    ZeroMemory(&Data::g.gpus[0], sizeof(Data::g.gpus[0]));
    ZeroMemory(Busy, sizeof(Busy));
    Clock = 0;
    CheckNodes(Data::g.gpus[0]);
    CheckGpuValues(Data::g.gpus[0]);
    CheckSmallSamples(Data::g.gpus[0], 96);
    CheckSmallSamples(Data::g.gpus[0], 192);
    CheckListedAdapters();
}

static HRGN UpdateRegion(HWND Window)
{
    HRGN Update = CreateRectRgn(0, 0, 0, 0);

    GetUpdateRgn(Window, Update, FALSE);
    return Update;
}

/* Paints what is out of date, then checks that a full repaint shows the same picture */
static void CheckPicture(HWND Window, const char *What)
{
    RECT Client;
    HDC Dc[2], Screen;
    HBITMAP Bitmap[2];
    HGDIOBJ Old[2];
    BITMAPINFO Info = {};
    DWORD *Pixels[2];
    int Different = 0;

    GetClientRect(Window, &Client);
    Info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    Info.bmiHeader.biWidth = Client.right;
    Info.bmiHeader.biHeight = -Client.bottom;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Screen = GetDC(Window);
    for (int i = 0; i < 2; i++)
    {
        Dc[i] = CreateCompatibleDC(NULL);
        Bitmap[i] = CreateDIBSection(Dc[i], &Info, DIB_RGB_COLORS, (void **)&Pixels[i], NULL, 0);
        Old[i] = SelectObject(Dc[i], Bitmap[i]);
        if (i)
            InvalidateRect(Window, NULL, FALSE);
        UpdateWindow(Window);
        ok(BitBlt(Dc[i], 0, 0, Client.right, Client.bottom, Screen, 0, 0, SRCCOPY), "%s: cannot read the page\n", What);
    }
    GdiFlush();
    for (int i = 0; i < Client.right * Client.bottom; i++)
        Different += ((Pixels[0][i] ^ Pixels[1][i]) & 0xffffff) != 0;
    ok(!Different, "%s: %d pixels are out of date\n", What, Different);
    for (int i = 0; i < 2; i++)
    {
        SelectObject(Dc[i], Old[i]);
        DeleteObject(Bitmap[i]);
        DeleteDC(Dc[i]);
    }
    ReleaseDC(Window, Screen);
}

static void CheckParts(PerformancePage *Page, UINT Tiles, BOOL Pane, const char *What)
{
    HRGN Update = UpdateRegion(Page->hwnd);

    for (int i = 0; i < Page->TileCount(); i++)
    {
        ok(!RectInRegion(Update, &Page->tiles[i]) == !(Tiles & (1 << i)), "%s: tile %d is %s\n", What, i,
           Tiles & (1 << i) ? "not repainted" : "repainted");
    }
    ok(!RectInRegion(Update, &Page->rcPane) == !Pane, "%s: the pane is %s\n", What,
       Pane ? "not repainted" : "repainted");
    DeleteObject(Update);
    CheckPicture(Page->hwnd, What);
}

START_TEST(performance_repaint)
{
    Gdiplus::GdiplusStartupInput Input;
    ULONG_PTR Token;
    SysSnapshot &Sys = Data::g;
    PerformancePage *Page;
    HWND Parent;
    HRGN Update;
    RECT Title, Box;

    if (Gdiplus::GdiplusStartup(&Token, &Input, NULL) != Gdiplus::Ok)
    {
        ok(0, "GDI+ startup failed\n");
        return;
    }
    g_app.hInst = GetModuleHandleW(NULL);
    g_app.dpi = 96;
    Theme_Apply(TRUE, 96);
    Sys.nCpu = 1;
    Sys.cpuMHz = 1000;
    Sys.memTotal = 1024 * 1024 * 1024;
    Sys.memInUse = Sys.memTotal / 4;
    Sys.diskCount = 2;
    for (int i = 0; i < HIST_N; i++)
    {
        Sys.hCpu.Push(20.0f);
        Sys.hMem.Push(25.0f);
        Sys.disks[0].hActive.Push(0.0f);
        Sys.disks[1].hActive.Push(0.0f);
    }
    Sys.cpuTotalPct = 20;

    Parent = CreateWindowExW(WS_EX_TOPMOST, L"Static", L"", WS_POPUP | WS_VISIBLE, 0, 0, 780, 500, NULL, NULL,
                             g_app.hInst, NULL);
    Page = (PerformancePage *)CreatePerformancePage();
    Page->Create(Parent);
    ok(Page->hwnd != NULL, "no page, error %lu\n", GetLastError());
    if (!Page->hwnd)
        return;
    Page->selectionRestored = TRUE;
    MoveWindow(Page->hwnd, 0, 0, 780, 500, FALSE);
    ShowWindow(Page->hwnd, SW_SHOW);
    UpdateWindow(Page->hwnd);

    Page->OnTick();
    CheckParts(Page, 0, FALSE, "same content");

    Sys.hCpu.Push(80.0f);
    Sys.cpuTotalPct = 80;
    Page->OnTick();
    Update = UpdateRegion(Page->hwnd);
    SetRect(&Title, Page->rcPane.left, Page->rcPane.top, Page->rcPane.right, Page->rcPane.top + S(40));
    ok(!RectInRegion(Update, &Title), "The title is repainted with the graph\n");
    DeleteObject(Update);
    CheckParts(Page, 1, TRUE, "changed CPU load");

    Sys.disks[1].hActive.Push(50.0f);
    Page->OnTick();
    CheckParts(Page, 8, FALSE, "changed disk load");

    SendMessageW(Page->hwnd, WM_MOUSEMOVE, 0, MAKELPARAM(Page->tiles[1].left + 1, Page->tiles[1].top + 9));
    CheckParts(Page, 2, FALSE, "pointer on the memory");
    SendMessageW(Page->hwnd, WM_MOUSEMOVE, 0, MAKELPARAM(Page->tiles[2].left + 1, Page->tiles[2].top + 9));
    CheckParts(Page, 6, FALSE, "pointer on the first disk");
    SendMessageW(Page->hwnd, WM_MOUSELEAVE, 0, 0);
    CheckParts(Page, 4, FALSE, "pointer gone");

    SendMessageW(Page->hwnd, WM_LBUTTONDOWN, 0, MAKELPARAM(Page->tiles[1].left + 1, Page->tiles[1].top + 9));
    UpdateWindow(Page->hwnd);
    Sys.memInUse = Sys.memTotal / 2;
    Sys.hMem.Push(50.0f);
    Page->OnTick();
    CheckParts(Page, 2, TRUE, "changed memory load");

    /* Only half of the tile is painted with its new content, so the tile is still out of date */
    Sys.disks[1].hActive.Push(90.0f);
    Box = Page->tiles[3];
    Box.right = Box.left + S(52);
    InvalidateRect(Page->hwnd, &Box, FALSE);
    UpdateWindow(Page->hwnd);
    Page->OnTick();
    CheckParts(Page, 8, FALSE, "tile painted in part");

    Sys.diskCount = 1;
    Page->OnTick();
    CheckPicture(Page->hwnd, "a disk less");
    DestroyWindow(Parent);
    Gdiplus::GdiplusShutdown(Token);
}

static BOOL Near(DWORD Pixel, COLORREF Color)
{
    return abs((int)(Pixel >> 16 & 0xff) - GetRValue(Color)) <= 3 && abs((int)(Pixel >> 8 & 0xff) - GetGValue(Color)) <= 3 &&
           abs((int)(Pixel & 0xff) - GetBValue(Color)) <= 3;
}

static void CheckGraph(HDC Dc, const DWORD *Pixels, int Width, int Height, const RECT &Area, const HistRing &Ring,
                       const HistRing *Second)
{
    const COLORREF Around = RGB(1, 254, 3), Line = RGB(10, 120, 200), Back = RGB(255, 255, 255);
    const COLORREF Fill = RGB(255 - 245 * 40 / 255, 255 - 135 * 40 / 255, 255 - 55 * 40 / 255);
    COLORREF Border = Blend(Back, Line, 120 * 100 / 255);
    RECT All = { 0, 0, Width, Height };
    GraphStyle Style;
    int Outside = 0, Edge = 0, Middle = (Area.left + Area.right) / 2;

    ZeroMemory(&Style, sizeof(Style));
    Style.line = Line;
    Style.border = TRUE;
    Style.yMax = 100;
    Style.second = Second;
    FillRect32(Dc, All, Around);
    DrawGraph(Dc, Area, &Ring, Style);
    GdiFlush();
    for (int Y = 0; Y < Height; Y++)
    {
        for (int X = 0; X < Width; X++)
        {
            DWORD Pixel = Pixels[Y * Width + X];
            if (X < Area.left || X >= Area.right || Y < Area.top || Y >= Area.bottom)
                Outside += !Near(Pixel, Around);
            else if (X == Area.left || X == Area.right - 1 || Y == Area.top || Y == Area.bottom - 1)
                Edge += !Near(Pixel, Border);
        }
    }
    ok(!Outside, "%s: %d pixels drawn outside\n", wine_dbgstr_rect(&Area), Outside);
    ok(!Edge, "%s: %d border pixels missing\n", wine_dbgstr_rect(&Area), Edge);
    if (Second || Area.bottom - Area.top < 40)
        return;
    int Level = Area.bottom - 1 - (int)(Ring.Last() * (Area.bottom - Area.top - 2) / 100);
    ok(Near(Pixels[(Level - 5) * Width + Middle], Back), "%s: %06lx above the line\n", wine_dbgstr_rect(&Area),
       Pixels[(Level - 5) * Width + Middle]);
    ok(Near(Pixels[(Level + 5) * Width + Middle], Ring.count > 1 ? Fill : Back), "%s: %06lx below the line\n",
       wine_dbgstr_rect(&Area), Pixels[(Level + 5) * Width + Middle]);
    ok((Pixels[Level * Width + Middle] >> 16 & 0xff) < 0x50 || Ring.count < 2,
       "%s: %06lx on the line\n", wine_dbgstr_rect(&Area), Pixels[Level * Width + Middle]);
}

START_TEST(performance_graph)
{
    static const RECT Areas[] =
    {
        { 3, 4, 11, 12 }, { 3, 4, 83, 54 }, { 3, 4, 303, 154 }, { 3, 4, 12, 154 }, { 3, 4, 303, 13 }
    };
    const int Width = 310, Height = 160;
    Gdiplus::GdiplusStartupInput Input;
    ULONG_PTR Token;
    BITMAPINFO Info = {};
    HistRing Level, Single, Jagged;
    HBITMAP Bitmap;
    DWORD *Pixels;
    HGDIOBJ Old;
    HDC Dc;

    if (Gdiplus::GdiplusStartup(&Token, &Input, NULL) != Gdiplus::Ok)
    {
        ok(0, "GDI+ startup failed\n");
        return;
    }
    g_app.dpi = 96;
    Theme_Apply(FALSE, 96);
    Info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    Info.bmiHeader.biWidth = Width;
    Info.bmiHeader.biHeight = -Height;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Dc = CreateCompatibleDC(NULL);
    Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (void **)&Pixels, NULL, 0);
    Old = Bitmap ? SelectObject(Dc, Bitmap) : NULL;
    ok(Old != NULL, "Cannot create graph surface\n");
    if (!Old)
        return;
    Level.count = Single.count = Jagged.count = 0;
    Single.Push(50.0f);
    for (int i = 0; i < HIST_N; i++)
    {
        Level.Push(50.0f);
        Jagged.Push(i % 2 ? 200.0f : -100.0f);
    }
    for (UINT i = 0; i < ARRAYSIZE(Areas); i++)
    {
        CheckGraph(Dc, Pixels, Width, Height, Areas[i], Level, NULL);
        CheckGraph(Dc, Pixels, Width, Height, Areas[i], Single, NULL);
        CheckGraph(Dc, Pixels, Width, Height, Areas[i], Jagged, &Level);
        CheckGraph(Dc, Pixels, Width, Height, Areas[i], Level, &Jagged);
    }
    SelectObject(Dc, Old);
    DeleteObject(Bitmap);
    DeleteDC(Dc);
    Gdiplus::GdiplusShutdown(Token);
}
