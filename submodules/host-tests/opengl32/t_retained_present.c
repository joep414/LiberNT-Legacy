/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A frame in a buffer of the ICD reaches the window with and without a compositor
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "../../../dll/opengl/opengl32/icdload.c"

#include <stdio.h>

#define WINDOW ((HWND)(ULONG_PTR)0x1234)
#define DC ((HDC)(ULONG_PTR)0x5678)
#define SHARE ((HANDLE)(ULONG_PTR)77)
#define RELEASE ((HANDLE)(ULONG_PTR)88)
#define COMPLETION ((HANDLE)(ULONG_PTR)99)

static BOOL CompositorRunning, WindowVisible = TRUE;
static struct ICD_Data Icd;
static struct wgl_dc_data DcData;
static ULONG PublishCalls, PresentCalls, ReleaseCalls;
static WGL_PRESENTBUFFERS LastPresent;
static int Checks, Failures;

#define CHECK(Condition) \
    do { ++Checks; if (!(Condition)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #Condition); ++Failures; } } while (0)

int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File, const char *Function, const int Line, const char *Format, ...) { return 0; }
DWORD WINAPI GetLastError(VOID) { return ERROR_SUCCESS; }
ULONG WINAPI GetTickCount(VOID) { return 0; }
HWND WINAPI WindowFromDC(HDC hdc) { return hdc == DC ? WINDOW : NULL; }
BOOL WINAPI GetWindowRect(HWND hWnd, LPRECT Rect) { return FALSE; }
BOOL WINAPI ClientToScreen(HWND hWnd, LPPOINT Point) { return FALSE; }
BOOL WINAPI GetClientRect(HWND hWnd, LPRECT Rect) { Rect->left = Rect->top = 0; Rect->right = 304; Rect->bottom = 201; return TRUE; }
BOOL WINAPI OffsetRect(LPRECT Rect, int Dx, int Dy) { return TRUE; }
BOOL WINAPI IsRectEmpty(const RECT *Rect) { return Rect->left >= Rect->right || Rect->top >= Rect->bottom; }
BOOL WINAPI IsIconic(HWND hWnd) { return FALSE; }
BOOL WINAPI IsWindowVisible(HWND hWnd) { return WindowVisible; }
HANDLE WINAPI GetPropW(HWND hWnd, LPCWSTR String) { return NULL; }
/* The queue of the worker is not usable, each frame is published at once */
BOOL WINAPI InitOnceExecuteOnce(PINIT_ONCE InitOnce, PINIT_ONCE_FN InitFn, PVOID Parameter, PVOID *Context) { return TRUE; }
DWORD WINAPI WaitForSingleObject(HANDLE Handle, DWORD Milliseconds) { return Handle == COMPLETION ? WAIT_OBJECT_0 : WAIT_FAILED; }
BOOL WINAPI SetEvent(HANDLE Handle) { ReleaseCalls += Handle == RELEASE; return TRUE; }
DWORD_PTR NTAPI NtUserCallOneParam(DWORD_PTR Param, DWORD Routine) { return Routine == DWM_ROUTINE_ISENABLED && CompositorRunning; }
struct wgl_dc_data *IntGetDcData(HDC hdc) { return hdc == DC ? &DcData : NULL; }

static HRESULT WINAPI
Publish(HWND Window, LUID Luid, HANDLE Surface, UINT Width, UINT Height, HANDLE ReleaseEvent, DWORD Flags)
{
    ++PublishCalls;
    CHECK(Window == WINDOW && Surface == SHARE && ReleaseEvent == RELEASE);
    return CompositorRunning ? S_OK : HRESULT_FROM_WIN32(ERROR_NOT_READY);
}

static BOOL WINAPI
Present(HDC hdc, PWGL_PRESENTBUFFERS Data)
{
    ++PresentCalls;
    LastPresent = *Data;
    return TRUE;
}

static BOOL
Swap(BOOL Running)
{
    WGL_PRESENTBUFFERS_CB_RETAINED Callback;

    RtlZeroMemory(&Callback, sizeof(Callback));
    Callback.Base.Version = WGL_PRESENTBUFFERS_CB_RETAINED_VERSION;
    Callback.Base.PrivateData = &Callback;
    Callback.SharedSurface = SHARE;
    Callback.Width = 304;
    Callback.Height = 201;
    Callback.ReleaseEvent = RELEASE;
    Callback.CompletionEvent = COMPLETION;
    CompositorRunning = Running;
    PublishCalls = PresentCalls = ReleaseCalls = 0;
    RtlZeroMemory(&LastPresent, sizeof(LastPresent));
    return wglPresentBuffers(DC, &Callback.Base);
}

int main(void)
{
    Icd.DrvPresentBuffers = Present;
    DcData.icd_data = &Icd;
    DwmDxPublishWindowSurface = Publish;

    /* The compositor takes the buffer and gives it back later */
    CHECK(Swap(TRUE));
    CHECK(PublishCalls == 1);
    CHECK(PresentCalls == 0);
    CHECK(ReleaseCalls == 0);

    /* Nobody would show a published buffer: the ICD draws it into the window, and keeps it */
    CHECK(Swap(FALSE));
    CHECK(PublishCalls == 0);
    CHECK(PresentCalls == 1);
    CHECK(LastPresent.hSurface == NULL);
    CHECK(LastPresent.PrivateData != NULL);
    CHECK(ReleaseCalls == 1);

    /* The compositor can start at any time */
    CHECK(Swap(TRUE));
    CHECK(PublishCalls == 1);
    CHECK(PresentCalls == 0);

    WindowVisible = FALSE;
    CHECK(Swap(TRUE));
    CHECK(PublishCalls == 0);
    CHECK(PresentCalls == 1);
    CHECK(ReleaseCalls == 1);

    printf("%s: %d checks, %d failures\n", __FILE__, Checks, Failures);
    return Failures != 0;
}
