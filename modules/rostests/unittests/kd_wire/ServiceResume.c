/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A served debug service request steps over its breakpoint only when the debugger left the PC alone
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#include <apitest.h>
#include <kdresume.h>

#define SERVICE_BREAKPOINT ((ULONG_PTR)0x80064A28)
#define ELSEWHERE ((ULONG_PTR)0x80001000)

static
VOID
TestDebuggerLeftPc(VOID)
{
    ok_ptr((PVOID)KdpServiceResumePc(SERVICE_BREAKPOINT, SERVICE_BREAKPOINT, sizeof(UCHAR)),
           (PVOID)(SERVICE_BREAKPOINT + sizeof(UCHAR)));
    ok_ptr((PVOID)KdpServiceResumePc(SERVICE_BREAKPOINT, SERVICE_BREAKPOINT, sizeof(USHORT)),
           (PVOID)(SERVICE_BREAKPOINT + sizeof(USHORT)));
    ok_ptr((PVOID)KdpServiceResumePc(SERVICE_BREAKPOINT, SERVICE_BREAKPOINT, sizeof(ULONG)),
           (PVOID)(SERVICE_BREAKPOINT + sizeof(ULONG)));
}

static
VOID
TestDebuggerSteppedPastBreakpoint(VOID)
{
    ok_ptr((PVOID)KdpServiceResumePc(SERVICE_BREAKPOINT,
                                     SERVICE_BREAKPOINT + sizeof(UCHAR),
                                     sizeof(UCHAR)),
           (PVOID)(SERVICE_BREAKPOINT + sizeof(UCHAR)));
    ok_ptr((PVOID)KdpServiceResumePc(SERVICE_BREAKPOINT,
                                     SERVICE_BREAKPOINT + sizeof(ULONG),
                                     sizeof(ULONG)),
           (PVOID)(SERVICE_BREAKPOINT + sizeof(ULONG)));
}

static
VOID
TestDebuggerMovedPc(VOID)
{
    ok_ptr((PVOID)KdpServiceResumePc(SERVICE_BREAKPOINT, ELSEWHERE, sizeof(UCHAR)),
           (PVOID)ELSEWHERE);
    ok_ptr((PVOID)KdpServiceResumePc(SERVICE_BREAKPOINT, SERVICE_BREAKPOINT - 2, sizeof(UCHAR)),
           (PVOID)(SERVICE_BREAKPOINT - 2));
}

START_TEST(ServiceResume)
{
    TestDebuggerLeftPc();
    TestDebuggerSteppedPastBreakpoint();
    TestDebuggerMovedPc();
}
