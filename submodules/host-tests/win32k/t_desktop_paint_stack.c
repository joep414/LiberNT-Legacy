/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The desktop window paints on enough kernel stack however deep the erase message arrives
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/user/ntuser/desktop.c"
#include <hostrt.h>

#define DESKTOP_DC ((HDC)1)

SPIVALUES gspv;

static SIZE_T StackLeft, PaintStack;
static ULONG Paints, NewStacks;
static BOOL Composited, NoMemory;

NTSTATUS NTAPI KeExpandKernelStackAndCallout(PEXPAND_STACK_CALLOUT Callout, PVOID Parameter, SIZE_T Size)
{
    SIZE_T Saved = StackLeft;

    HOST_CHECK(Size <= MAXIMUM_EXPANSION_SIZE);
    if (StackLeft < Size)
    {
        if (NoMemory)
            return STATUS_NO_MEMORY;
        NewStacks++;
        StackLeft = Size;
    }
    Callout(Parameter);
    StackLeft = Saved;
    return STATUS_SUCCESS;
}

BOOL IntCompositionTakeDesktopErase(HDC hdc) { HOST_CHECK(hdc == DESKTOP_DC); return Composited; }

BOOL FASTCALL GreGetDCOrgEx(HDC hdc, PPOINTL Origin, PRECTL Rect)
{
    HOST_CHECK(hdc == DESKTOP_DC);
    Paints++;
    PaintStack = StackLeft;
    return TRUE;
}

INT FASTCALL GdiGetClipBox(HDC hdc, LPRECT Rect) { HOST_CHECK(hdc == DESKTOP_DC); return NULLREGION; }

static LRESULT Erase(SIZE_T Left)
{
    LRESULT Result = -1;

    StackLeft = Left;
    Paints = NewStacks = 0;
    PaintStack = 0;
    HOST_CHECK(DesktopWindowProc(NULL, WM_ERASEBKGND, (WPARAM)DESKTOP_DC, 0, &Result));
    HOST_CHECK(StackLeft == Left);
    return Result;
}

int main(void)
{
    HOST_CHECK(Erase(PAGE_SIZE) == TRUE);
    HOST_CHECK(Paints == 1);
    HOST_CHECK(PaintStack >= KERNEL_LARGE_STACK_COMMIT);

    HOST_CHECK(Erase(MAXIMUM_EXPANSION_SIZE) == TRUE);
    HOST_CHECK(Paints == 1);
    HOST_CHECK(NewStacks == 0);

    NoMemory = TRUE;
    HOST_CHECK(Erase(PAGE_SIZE) == FALSE);
    HOST_CHECK(Paints == 0);

    Composited = TRUE;
    HOST_CHECK(Erase(PAGE_SIZE) == TRUE);
    HOST_CHECK(Paints == 0);
    return HOST_CHECK_DONE();
}
