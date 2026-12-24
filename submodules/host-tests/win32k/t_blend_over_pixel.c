/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The blend of a whole 32 bpp pixel gives the same channels as the blend of each channel
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <win32k.h>
#include <hostrt.h>

static ULONG
BlendChannels(ULONG Source, ULONG Dest)
{
    ULONG Alpha = Source >> 24, Result = 0, Shift;

    for (Shift = 0; Shift < 32; Shift += 8)
        Result |= (ULONG)DIB_BlendOver((Source >> Shift) & 255, (Dest >> Shift) & 255, Alpha) << Shift;
    return Result;
}

int
main(void)
{
    ULONG Alpha, Source, Dest, Wrong = 0;

    /* Every alpha, source and destination value, in each channel next to different neighbours */
    for (Alpha = 0; Alpha < 256; Alpha++)
    {
        for (Source = 0; Source < 256; Source++)
        {
            for (Dest = 0; Dest < 256; Dest++)
            {
                ULONG SourcePixel = Alpha << 24 | Source << 16 | (Source ^ 255) << 8 | (Source * 7 & 255);
                ULONG DestPixel = (Dest ^ 85) << 24 | Dest << 16 | (Dest ^ 255) << 8 | (Dest * 11 & 255);

                if (DIB_BlendOverPixel(SourcePixel, DestPixel) != BlendChannels(SourcePixel, DestPixel))
                    Wrong++;
            }
        }
    }
    HOST_CHECK(Wrong == 0);
    HOST_CHECK(DIB_BlendOverPixel(0x80FFFFFF, 0xFFFFFFFF) == 0xFFFFFFFF);
    HOST_CHECK(DIB_BlendOverPixel(0x00000000, 0x12345678) == 0x12345678);
    return HOST_CHECK_DONE();
}
