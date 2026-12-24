/*
 * PROJECT:     ReactOS Task Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Double buffering, GDI/GDI+ drawing helpers, graphs, formatting
 * COPYRIGHT:   Copyright 2026 Ahmed Arif <arif193@gmail.com>
 */

#include "app.h"

using namespace Gdiplus;

/* ------------------------------------------------------------------ */
/*  Double buffer                                                      */
/* ------------------------------------------------------------------ */

HDC BufPaint::Begin(HDC hdcTarget, const RECT* rcPaint)
{
    target = hdcTarget;
    rc = *rcPaint;
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    if (w < 1) w = 1;
    if (h < 1) h = 1;

    /* Bound transient paint storage. A full 4K 32-bpp compatible bitmap is
       over 31 MiB; direct painting is preferable to that memory spike. */
    if ((ULONGLONG)w * h > 4 * 1024 * 1024)
    {
        dc = target;
        return dc;
    }

    dc = CreateCompatibleDC(target);
    if (dc)
        bmp = CreateCompatibleBitmap(target, w, h);
    if (!dc || !bmp)
    {
        if (bmp) DeleteObject(bmp);
        if (dc) DeleteDC(dc);
        bmp = NULL;
        dc = target;
        return dc;
    }
    bmpOld = (HBITMAP)SelectObject(dc, bmp);
    if (!bmpOld || bmpOld == (HBITMAP)HGDI_ERROR)
    {
        DeleteObject(bmp);
        DeleteDC(dc);
        bmp = NULL;
        bmpOld = NULL;
        dc = target;
        return dc;
    }
    SetViewportOrgEx(dc, -rc.left, -rc.top, NULL);
    return dc;
}

void BufPaint::End(void)
{
    if (!dc) return;
    if (dc == target)
    {
        dc = NULL;
        target = NULL;
        return;
    }
    SetViewportOrgEx(dc, 0, 0, NULL);
    BitBlt(target, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top,
           dc, 0, 0, SRCCOPY);
    SelectObject(dc, bmpOld);
    DeleteObject(bmp);
    DeleteDC(dc);
    dc = NULL; bmp = NULL; bmpOld = NULL;
}

/* ------------------------------------------------------------------ */
/*  Primitives                                                         */
/* ------------------------------------------------------------------ */

Color GP(COLORREF c, BYTE a)
{
    return Color(a, GetRValue(c), GetGValue(c), GetBValue(c));
}

void FillRect32(HDC dc, const RECT& r, COLORREF c)
{
    COLORREF old = SetBkColor(dc, c);
    ExtTextOutW(dc, 0, 0, ETO_OPAQUE, &r, L"", 0, NULL);
    SetBkColor(dc, old);
}

static void AddRoundPath(GraphicsPath& path, const RectF& r, float rad)
{
    float d = rad * 2.0f;
    if (d > r.Width) d = r.Width;
    if (d > r.Height) d = r.Height;
    path.AddArc(r.X, r.Y, d, d, 180, 90);
    path.AddArc(r.X + r.Width - d, r.Y, d, d, 270, 90);
    path.AddArc(r.X + r.Width - d, r.Y + r.Height - d, d, d, 0, 90);
    path.AddArc(r.X, r.Y + r.Height - d, d, d, 90, 90);
    path.CloseFigure();
}

void FillRoundRect(HDC dc, const RECT& r, COLORREF fill, COLORREF border, int radius)
{
    RECT clip, part;
    RECT outline = { r.left - 1, r.top - 1, r.right, r.bottom };

    int saved = SaveDC(dc);
    IntersectClipRect(dc, outline.left, outline.top, outline.right, outline.bottom);
    int visible = GetClipBox(dc, &clip);
    RestoreDC(dc, saved);
    if (visible != ERROR)
    {
        if (!IntersectRect(&part, &clip, &outline))
            return;
        /* Nothing but the fill lies between the corners */
        if (part.left > r.left && part.right < r.right - 1 &&
            part.top > r.top + radius && part.bottom < r.bottom - 1 - radius)
        {
            if (fill != CLR_NONE)
                FillRect32(dc, part, fill);
            return;
        }
    }

    Graphics g(dc);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(PixelOffsetModeHalf);

    RectF rf((float)r.left, (float)r.top,
             (float)(r.right - r.left), (float)(r.bottom - r.top));

    GraphicsPath path(FillModeAlternate);
    if (radius > 0)
        AddRoundPath(path, RectF(rf.X, rf.Y, rf.Width - 1.0f, rf.Height - 1.0f), (float)radius);
    else
        path.AddRectangle(RectF(rf.X, rf.Y, rf.Width - 1.0f, rf.Height - 1.0f));

    if (fill != CLR_NONE)
    {
        SolidBrush br(GP(fill));
        g.FillPath((Brush*)&br, &path);
    }
    if (border != CLR_NONE)
    {
        Pen pen(GP(border), 1.0f);
        g.DrawPath(&pen, &path);
    }
}

void DrawTextClip(HDC dc, const WCHAR* txt, const RECT& r, HFONT f, COLORREF c, UINT dtFlags)
{
    if (!txt || !*txt) return;
    HGDIOBJ old = SelectObject(dc, f);
    SetTextColor(dc, c);
    SetBkMode(dc, TRANSPARENT);
    RECT rc = r;
    DrawTextW(dc, txt, -1, &rc, dtFlags | DT_NOPREFIX);
    SelectObject(dc, old);
}

void DrawVLine(HDC dc, int x, int y0, int y1, COLORREF c)
{
    RECT r = { x, y0, x + 1, y1 };
    FillRect32(dc, r, c);
}

void DrawHLine(HDC dc, int y, int x0, int x1, COLORREF c)
{
    RECT r = { x0, y, x1, y + 1 };
    FillRect32(dc, r, c);
}

/* ------------------------------------------------------------------ */
/*  Graph rendering (Win11 perf style: grid + line + soft fill)        */
/* ------------------------------------------------------------------ */

struct GraphPoint { double x, y; };

static DWORD Over(DWORD under, DWORD over, UINT alpha)
{
    DWORD result = 0;
    for (int shift = 0; shift < 24; shift += 8)
    {
        UINT channel = ((under >> shift) & 0xFF) * (255 - alpha) + ((over >> shift) & 0xFF) * alpha;
        result |= ((channel + 127) / 255) << shift;
    }
    return result;
}

static DWORD DibColor(COLORREF c)
{
    return RGB(GetBValue(c), GetGValue(c), GetRValue(c));
}

struct GraphRaster
{
    int    w, h;
    DWORD* pixels;
    DWORD* rows;     /* plain row and horizontal grid row */
    int*   first;    /* covered rows of each column */
    int*   last;
    int*   top;      /* first filled row of each column */
    BYTE*  cover;    /* line coverage, zero outside first..last */

    void Segment(const GraphPoint& a, const GraphPoint& b, double half, BOOL round);
    void Stroke(const GraphPoint* pts, int n, double width, double dash);
    void Blit(DWORD color, UINT alpha);
};

void GraphRaster::Segment(const GraphPoint& a, const GraphPoint& b, double half, BOOL round)
{
    double dx = b.x - a.x, dy = b.y - a.y, reach = half + 0.5;
    double length = sqrt(dx * dx + dy * dy);
    int x0 = max((int)floor(min(a.x, b.x) - reach), 0);
    int x1 = min((int)ceil(max(a.x, b.x) + reach), w);

    if (length < 0.001)
        return;
    dx /= length;
    dy /= length;
    for (int x = x0; x < x1; x++)
    {
        double px = x + 0.5 - a.x, from = 0, to = length;
        if (fabs(dx) > 0.001)
        {
            double near0 = (px - reach) / dx, near1 = (px + reach) / dx;
            from = min(max(min(near0, near1), 0.0), length);
            to = min(max(max(near0, near1), 0.0), length);
        }
        double end0 = a.y + from * dy, end1 = a.y + to * dy;
        int y0 = max((int)floor(min(end0, end1) - reach), 0);
        int y1 = min((int)ceil(max(end0, end1) + reach), h);
        for (int y = y0; y < y1; y++)
        {
            double py = y + 0.5 - a.y;
            double along = px * dx + py * dy, across = fabs(px * dy - py * dx);
            double beyond = max(-along, along - length), part;
            if (round && beyond > 0)
                across = sqrt(across * across + beyond * beyond);
            part = reach - across;
            if (!round)
                part = min(part, 0.5 - beyond);
            if (part <= 0)
                continue;
            BYTE value = part >= 1 ? 255 : (BYTE)(part * 255 + 0.5);
            BYTE* at = &cover[y * w + x];
            if (value > *at)
                *at = value;
            first[x] = min(first[x], y);
            last[x] = max(last[x], y);
        }
    }
}

void GraphRaster::Stroke(const GraphPoint* pts, int n, double width, double dash)
{
    double done = 0;
    BOOL on = TRUE;

    for (int i = 1; i < n; i++)
    {
        if (!dash)
        {
            Segment(pts[i - 1], pts[i], width / 2, TRUE);
            continue;
        }
        double dx = pts[i].x - pts[i - 1].x, dy = pts[i].y - pts[i - 1].y;
        double length = sqrt(dx * dx + dy * dy);
        for (double at = 0; at < length; )
        {
            double end = min(at + dash - done, length);
            GraphPoint a = { pts[i - 1].x + dx * at / length, pts[i - 1].y + dy * at / length };
            GraphPoint b = { pts[i - 1].x + dx * end / length, pts[i - 1].y + dy * end / length };
            if (on)
                Segment(a, b, width / 2, FALSE);
            done += end - at;
            at = end;
            if (done > dash - 0.001)
            {
                done = 0;
                on = !on;
            }
        }
    }
}

void GraphRaster::Blit(DWORD color, UINT alpha)
{
    for (int x = 0; x < w; x++)
    {
        for (int y = first[x]; y <= last[x]; y++)
        {
            BYTE* at = &cover[y * w + x];
            if (*at)
                pixels[y * w + x] = Over(pixels[y * w + x], color, *at * alpha / 255);
            *at = 0;
        }
        first[x] = h;
        last[x] = -1;
    }
}

static void DrawGraphPixels(GraphRaster& g, const HistRing* h, const GraphStyle& gs)
{
    int w = g.w, ht = g.h;
    COLORREF back = g_t.dark ? Blend(g_t.listBg, RGB(0, 0, 0), 20)
                             : RGB(0xFF, 0xFF, 0xFF);
    DWORD bg = DibColor(back), line = DibColor(gs.line);
    DWORD gridColor = DibColor(gs.neutralGrid ? g_t.textSec : gs.line);
    /* A grid line straddles two pixels, each half covered */
    UINT gridAlpha = (g_t.dark ? 46 : 36) / 2;
    int cols = gs.gridColumns ? gs.gridColumns : 10;
    int rows = gs.gridRows ? gs.gridRows : 4;

    for (int x = 0; x < w; x++)
    {
        g.rows[x] = bg;
        g.first[x] = ht;
        g.last[x] = -1;
    }
    for (int i = 1; gs.grid && i < cols; i++)
    {
        int x = MulDiv(w, i, cols);
        for (int at = max(x - 1, 0); at <= x && at < w; at++)
            g.rows[at] = Over(g.rows[at], gridColor, gridAlpha);
    }
    for (int x = 0; x < w; x++)
        g.rows[w + x] = Over(g.rows[x], gridColor, gridAlpha);
    for (int y = 0; y < ht; y++)
        CopyMemory(&g.pixels[y * w], g.rows, w * sizeof(DWORD));
    for (int i = 1; gs.grid && i < rows; i++)
    {
        int y = MulDiv(ht, i, rows);
        for (int at = max(y - 1, 0); at <= y && at < ht; at++)
            CopyMemory(&g.pixels[at * w], &g.rows[w], w * sizeof(DWORD));
    }

    double yMax = gs.yMax;
    if (yMax <= 0)
    {
        /* auto-scale to a tidy ceiling above the peak */
        double peak = h ? h->Max() : 0;
        if (gs.second && gs.second->Max() > peak) peak = gs.second->Max();
        double ceil0 = 1024.0;          /* 1 KB/s floor */
        while (ceil0 < peak) ceil0 *= 2;
        yMax = ceil0;
    }

    /* build polyline; ring holds HIST_N samples across the width */
    const HistRing* series[2] = { h, gs.second };
    for (int s = 1; s >= 0; s--)
    {
        const HistRing* hr = series[s];
        if (!hr || hr->count < 2) continue;

        GraphPoint pts[HIST_N];
        int n = hr->count;
        /* newest sample pinned at right edge; window slides left */
        for (int i = 0; i < n; i++)
        {
            double t = hr->v[i] / yMax;
            if (!(t > 0)) t = 0;
            if (t > 1) t = 1;
            double height = t * (ht - 2);
            if (height > 0 && height < gs.minPositiveHeight)
                height = gs.minPositiveHeight;
            pts[i].x = w - 1 - (double)(n - 1 - i) * (w - 1) / (HIST_N - 1);
            pts[i].y = ht - 1 - height;
        }

        if (s == 0)
        {
            /* soft fill under primary line */
            int left = max((int)ceil(pts[0].x - 0.5), 0), highest = ht;
            for (int x = left, i = 1; x < w - 1; x++)
            {
                double at = x + 0.5;
                while (i < n - 1 && pts[i].x < at) i++;
                double top = pts[i - 1].y + (pts[i].y - pts[i - 1].y) * (at - pts[i - 1].x) / (pts[i].x - pts[i - 1].x);
                g.top[x] = max((int)ceil(top - 0.5), 0);
                highest = min(highest, g.top[x]);
            }
            DWORD from = CLR_NONE, to = 0;
            for (int y = highest; y < ht - 1; y++)
            {
                DWORD* row = &g.pixels[y * w];
                for (int x = left; x < w - 1; x++)
                {
                    if (y < g.top[x])
                        continue;
                    if (row[x] != from)
                    {
                        from = row[x];
                        to = Over(from, line, g_t.dark ? 60 : 40);
                    }
                    row[x] = to;
                }
            }
            g.Stroke(pts, n, 1.6, 0);
            g.Blit(line, 255);
        }
        else
        {
            g.Stroke(pts, n, 1.4, 1.4 * 3);
            g.Blit(gs.secondLine ? DibColor(gs.secondLine) : line, 220);
        }
    }

    if (gs.border)
    {
        DWORD border = DibColor(Blend(back, gs.neutralGrid ? g_t.textSec : gs.line,
                                      (g_t.dark ? 140 : 120) * 100 / 255));
        for (int x = 0; x < w; x++)
            g.pixels[x] = g.pixels[(ht - 1) * w + x] = border;
        for (int y = 0; y < ht; y++)
            g.pixels[y * w] = g.pixels[y * w + w - 1] = border;
    }
}

void DrawGraph(HDC dc, const RECT& r, const HistRing* h, const GraphStyle& gs)
{
    int w = r.right - r.left;
    int ht = r.bottom - r.top;
    BITMAPINFO info;
    GraphRaster g;

    if (w < 8 || ht < 8 || w > 0x4000 || ht > 0x4000)
        return;

    SIZE_T area = (SIZE_T)w * ht;
    SIZE_T size = area * (sizeof(DWORD) + sizeof(BYTE)) + w * (2 * sizeof(DWORD) + 3 * sizeof(int));
    g.w = w;
    g.h = ht;
    g.pixels = (DWORD*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size);
    if (!g.pixels)
        return;
    g.rows = g.pixels + area;
    g.first = (int*)(g.rows + 2 * w);
    g.last = g.first + w;
    g.top = g.last + w;
    g.cover = (BYTE*)(g.top + w);
    DrawGraphPixels(g, h, gs);

    ZeroMemory(&info, sizeof(info));
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = w;
    info.bmiHeader.biHeight = -ht;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    SetDIBitsToDevice(dc, r.left, r.top, w, ht, 0, 0, 0, ht, g.pixels, &info, DIB_RGB_COLORS);
    HeapFree(GetProcessHeap(), 0, g.pixels);
}

/* ------------------------------------------------------------------ */
/*  Value formatting                                                   */
/* ------------------------------------------------------------------ */

void FmtThousands(ULONGLONG v, WCHAR* buf, int cch)
{
    WCHAR raw[32];
    StringCchPrintfW(raw, _countof(raw), L"%I64u", v);
    int len = lstrlenW(raw);
    int out = 0;
    for (int i = 0; i < len && out < cch - 1; i++)
    {
        if (i && ((len - i) % 3) == 0)
            buf[out++] = L',';
        buf[out++] = raw[i];
    }
    buf[out] = 0;
}

void FmtBytes(ULONGLONG v, WCHAR* buf, int cch)
{
    const WCHAR* unit = L"B";
    double d = (double)v;
    if (d >= 1024.0 * 1024.0 * 1024.0 * 1024.0) { d /= 1024.0 * 1024.0 * 1024.0 * 1024.0; unit = L"TB"; }
    else if (d >= 1024.0 * 1024.0 * 1024.0) { d /= 1024.0 * 1024.0 * 1024.0; unit = L"GB"; }
    else if (d >= 1024.0 * 1024.0) { d /= 1024.0 * 1024.0; unit = L"MB"; }
    else if (d >= 1024.0) { d /= 1024.0; unit = L"KB"; }
    StringCchPrintfW(buf, cch, (d >= 100 || d == (double)(LONGLONG)d) ? L"%.0f %s" : L"%.1f %s", d, unit);
}

void FmtMemMB(ULONGLONG v, WCHAR* buf, int cch)
{
    double mb = (double)v / (1024.0 * 1024.0);
    if (mb >= 1000.0)
    {
        WCHAR th[32];
        FmtThousands((ULONGLONG)mb, th, _countof(th));
        WCHAR frac[8];
        StringCchPrintfW(frac, _countof(frac), L"%.1f", mb - (double)(ULONGLONG)mb);
        /* "1,234.5 MB" - graft fractional digit onto grouped integer */
        StringCchPrintfW(buf, cch, L"%s%s MB", th, frac + 1);
    }
    else
    {
        StringCchPrintfW(buf, cch, L"%.1f MB", mb);
    }
}

void FmtRate(double bps, WCHAR* buf, int cch)
{
    if (bps < 1024.0 * 100.0)  /* < 0.1 MB/s */
    {
        StringCchPrintfW(buf, cch, L"%.1f KB/s", bps / 1024.0);
        return;
    }
    StringCchPrintfW(buf, cch, L"%.1f MB/s", bps / (1024.0 * 1024.0));
}

void FmtMbps(double bps, WCHAR* buf, int cch)
{
    double mbps = bps * 8.0 / 1000000.0;
    StringCchPrintfW(buf, cch, L"%.1f Mbps", mbps);
}

void FmtPct(double p, WCHAR* buf, int cch)
{
    if (p < 0) p = 0;
    if (p > 100) p = 100;
    if (p < 9.95)
        StringCchPrintfW(buf, cch, L"%.1f%%", p);
    else
        StringCchPrintfW(buf, cch, L"%.0f%%", p);
}

void FmtCpuTime(LONGLONG t100ns, WCHAR* buf, int cch)
{
    ULONGLONG secs = (ULONGLONG)(t100ns / 10000000);
    StringCchPrintfW(buf, cch, L"%I64u:%02u:%02u",
                     secs / 3600, (UINT)((secs / 60) % 60), (UINT)(secs % 60));
}

void FmtUptime(ULONGLONG secs, WCHAR* buf, int cch)
{
    StringCchPrintfW(buf, cch, L"%I64u:%02u:%02u:%02u",
                     secs / 86400, (UINT)((secs / 3600) % 24),
                     (UINT)((secs / 60) % 60), (UINT)(secs % 60));
}
