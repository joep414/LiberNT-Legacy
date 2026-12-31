/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A video BIOS that polls the timer or reads back a VGA index does not fill the debug log
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "hal/halx86/generic/x86bios.c"
#include <hostrt.h>

static ULONG Reports;

ULONG DbgPrintEx(ULONG ComponentId, ULONG Level, PCSTR Format, ...)
{
    Reports++;
    return 0;
}

static VOID
Check(USHORT Port, UCHAR Size, BOOLEAN IsWrite, BOOLEAN Valid, ULONG Expected)
{
    BOOLEAN Result;

    Reports = 0;
    Result = ValidatePort(Port, Size, IsWrite);
    HOST_CHECK_MSG(Result == Valid && Reports == Expected, "port 0x%x, size %u, write %u: valid %u, %u reports", Port, Size,
                   IsWrite, Result, (unsigned)Reports);
}

int main(void)
{
    static const USHORT IndexPorts[] = { 0x3C4, 0x3CE, 0x3D4 };
    ULONG i;

    /* A delay loop latches the count of timer channel 1 and reads its two bytes */
    Check(0x43, 1, TRUE, TRUE, 0);
    Check(0x41, 1, FALSE, TRUE, 0);

    for (i = 0; i < RTL_NUMBER_OF(IndexPorts); i++)
    {
        Check(IndexPorts[i], 1, FALSE, TRUE, 0);
        Check(IndexPorts[i], 1, TRUE, TRUE, 0);
        Check(IndexPorts[i], 2, TRUE, TRUE, 0);
    }

    /* A word read of the CRTC index returns the data register in the high byte */
    Check(0x3D4, 2, FALSE, TRUE, 0);

    /* Some adapters open a window to their registers in the unused ports below the CRTC */
    Check(0x3D0, 2, FALSE, TRUE, 0);
    Check(0x3D0, 2, TRUE, TRUE, 0);
    Check(0x3D2, 2, FALSE, TRUE, 0);
    Check(0x3D2, 2, TRUE, TRUE, 0);
    Check(0x3D0, 1, FALSE, TRUE, 1);

    Check(0x1234, 1, FALSE, TRUE, 1);
    return HOST_CHECK_DONE();
}
