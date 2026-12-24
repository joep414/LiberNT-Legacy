/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The console window draws the rows it shows, not its whole screen buffer, and never shows an old row
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <hostcheck.h>

#define __LIBERNT__
#define TRUE 1
#define FALSE 0
#define ROWS 300
#define COLUMNS 200

typedef int BOOL;
typedef unsigned char BYTE;
typedef void *HWND, *HDC, *HFONT, *HBITMAP;
typedef struct { short X, Y; } COORD;
typedef struct { int left, top, right, bottom; } RECT;

enum { UPDATE_NONE, UPDATE_PENDING, UPDATE_BUSY };

struct console_window
{
    HDC mem_dc;
    HBITMAP bitmap, cursor_bitmap;
    HFONT font;
    COORD win_pos, cursor_pos;
    unsigned int win_width, win_height, cursor_size, sb_width, sb_height, last_update;
    int cursor_visible, update_state;
    BOOL size_from_window, in_size_move;
    BYTE *stale_rows;
    RECT update;
};

struct screen_buffer
{
    unsigned int width, height, cursor_size, vt_cursor_size, cursor_y, max_width, max_height;
    int cursor_visible;
    RECT win;
    struct { unsigned int width, height; } font;
};

struct console
{
    HWND win;
    struct console_window *window;
    struct screen_buffer *active;
};

unsigned HostChecks, HostCheckFailures;
static struct console_window Window;
static struct screen_buffer Buffer;
static struct console Console = { &Window, &Window, &Buffer };

/* What the cells and the bitmap hold, one number for each cell */
static unsigned Cells[ROWS][COLUMNS], Drawn[ROWS][COLUMNS], Shown[ROWS][COLUMNS], RowsDrawn;

#define min(a, b) ((a) < (b) ? (a) : (b))
#define max(a, b) ((a) > (b) ? (a) : (b))
#define GetTickCount() 0
#define IsWindowVisible(w) TRUE
#define GetDC(w) (&Window)
#define ReleaseDC(w, dc) ((void)0)
#define SelectObject(dc, object) ((void)(object))
#define DeleteObject(object) free(object)
#define GetWindowLongW(w, index) 0
#define GWL_STYLE 0
#define AdjustWindowRect(r, style, menu) ((void)0)
#define GetSystemMetrics(index) 0
#define SetScrollRange(w, bar, first, last, redraw) ((void)0)
#define SetScrollPos(w, bar, pos, redraw) ((void)0)
#define ShowScrollBar(w, bar, show) ((void)0)
#define SetWindowPos(w, after, x, y, cx, cy, flags) ((void)(dx + dy))
#define SystemParametersInfoW(action, param, r, flags) SetRect(r, 0, 0, 800, 600)
#define InvalidateRect(w, r, erase) ((void)0)
#define ScrollWindow(w, x, y, r, clip) Paint()
#define UpdateWindow(w) Paint()
#define GetFocus() NULL
#define CreateCaret(w, bitmap, cx, cy) ((void)0)
#define DestroyCaret() ((void)0)
#define shape_cursor(console) ((void)0)
#define update_window_cursor(console) ((void)0)
#define get_bounded_cursor_x(buffer) 0
#define update_content_backdrop(console) ((void)0)

static void Paint(void);

static void SetRect(RECT *r, int left, int top, int right, int bottom)
{
    r->left = left;
    r->top = top;
    r->right = right;
    r->bottom = bottom;
}

static HBITMAP CreateCompatibleBitmap(HDC dc, int cx, int cy)
{
    memset(Drawn, 0, sizeof(Drawn));
    return malloc(1);
}

static void empty_update_rect(struct screen_buffer *buffer, RECT *r)
{
    SetRect(r, buffer->width, buffer->height, 0, 0);
}

static void fill_mem_dc(struct console *console, const RECT *update)
{
    int x, y;

    for (y = update->top; y <= update->bottom; y++, RowsDrawn++)
        for (x = update->left; x <= update->right; x++)
            Drawn[y][x] = Cells[y][x];
}

#include "update_window.h"

/* As WM_PAINT does: the rows of the window come out of the bitmap */
static void Paint(void)
{
    draw_stale_rows(&Console);
    memcpy(Shown, Drawn, sizeof(Shown));
}

static void Check(const char *Name, unsigned Most)
{
    unsigned x, y, Old = 0;

    update_window(&Console);
    Paint();
    for (y = Buffer.win.top; y <= Buffer.win.bottom; y++)
        for (x = 0; x < Buffer.width; x++)
            Old += Shown[y][x] != Cells[y][x];
    HOST_CHECK_MSG(Old == 0, "%s: %u cells in the window are not what the buffer holds", Name, Old);
    HOST_CHECK_MSG(RowsDrawn <= Most, "%s: %u rows were drawn, %u are enough", Name, RowsDrawn, Most);
    RowsDrawn = 0;
}

static void Write(int Left, int Top, int Right, int Bottom)
{
    static unsigned Next;
    int x, y;

    for (y = Top; y <= Bottom; y++)
        for (x = Left; x <= Right; x++)
            Cells[y][x] = ++Next;
    Window.update.left = min(Window.update.left, Left);
    Window.update.top = min(Window.update.top, Top);
    Window.update.right = max(Window.update.right, Right);
    Window.update.bottom = max(Window.update.bottom, Bottom);
}

int main(void)
{
    unsigned i;

    Window.font = &Window;
    Buffer.width = 80;
    Buffer.height = ROWS;
    Buffer.font.width = 8;
    Buffer.font.height = 16;
    SetRect(&Buffer.win, 0, 0, 79, 19);
    empty_update_rect(&Buffer, &Window.update);
    Write(0, 0, 79, ROWS - 1);
    Check("first", 20);

    /* A live resize changes the width of the buffer at each step */
    for (i = 81; i < 90; i++)
    {
        Buffer.width = i;
        Buffer.win.right = i - 1;
        Write(0, 0, i - 1, ROWS - 1);
        Check("wider", 20);
    }
    Write(3, 5, 10, 6);
    Check("two rows", 2);
    Write(3, 18, 10, 22);
    Check("two rows in the window and three below", 2);

    Buffer.win.top += 100;
    Buffer.win.bottom += 100;
    Check("scrolled to rows not seen before", 20);
    Buffer.win.top += 1;
    Buffer.win.bottom += 1;
    Check("scrolled by one row", 1);
    Write(0, 0, 88, ROWS - 1);
    Check("all changed", 40);
    Buffer.win.top = 10;
    Buffer.win.bottom = 29;
    Check("scrolled back", 20);

    Buffer.height = 40;
    Buffer.win.top = 15;
    Buffer.win.bottom = 34;
    Write(0, 0, 88, 39);
    Check("shorter buffer", 40);

    free(Window.bitmap);
    free(Window.stale_rows);
    return HOST_CHECK_DONE();
}
