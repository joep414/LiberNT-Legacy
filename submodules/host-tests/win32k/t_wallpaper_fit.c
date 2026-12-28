/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A wallpaper is loaded no larger than the monitors show it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/user/user32/misc/wallpaperfit.c"

typedef struct _KDPC *PRKDPC;
typedef struct _KTIMER *PKTIMER;
typedef struct _IRP *PIRP;
#include <hostrt.h>

typedef struct _FIT_CASE
{
    SIZE Image;
    SIZE Monitors[2];
    UINT Count;
    BOOL Tile;
    UINT Style;
    BOOL Reduced;
    RECT Source;
    SIZE Target;
} FIT_CASE;

static const FIT_CASE Cases[] =
{
    { { 2560, 1440 }, { { 1280, 800 } }, 1, FALSE, 10, TRUE, { 128, 0, 2432, 1440 }, { 1280, 800 } },
    { { 1440, 2560 }, { { 1280, 800 } }, 1, FALSE, 10, TRUE, { 0, 830, 1440, 1730 }, { 1280, 800 } },
    { { 2560, 1440 }, { { 1280, 800 } }, 1, FALSE, 6, TRUE, { 0, 0, 2560, 1440 }, { 1280, 720 } },
    { { 2560, 1440 }, { { 1280, 800 } }, 1, FALSE, 2, TRUE, { 0, 0, 2560, 1440 }, { 1280, 800 } },
    { { 2560, 1440 }, { { 1280, 800 }, { 1920, 1080 } }, 2, FALSE, 10, TRUE, { 0, 0, 2560, 1440 }, { 1920, 1080 } },
    { { 4000, 4000 }, { { 1280, 1000 }, { 800, 1600 } }, 2, FALSE, 2, TRUE, { 0, 0, 4000, 4000 }, { 1280, 1600 } },
    { { 1280, 800 }, { { 1280, 800 } }, 1, FALSE, 10, FALSE },
    { { 640, 480 }, { { 1280, 800 } }, 1, FALSE, 2, FALSE },
    { { 640, 480 }, { { 1280, 800 } }, 1, FALSE, 6, FALSE },
    { { 640, 480 }, { { 1280, 800 } }, 1, FALSE, 10, FALSE },
    { { 2560, 600 }, { { 1280, 800 } }, 1, FALSE, 2, FALSE },
    { { 2560, 600 }, { { 1280, 800 } }, 1, FALSE, 10, FALSE },
    { { 2560, 1440 }, { { 1280, 800 } }, 1, FALSE, 0, FALSE },
    { { 2560, 1440 }, { { 1280, 800 } }, 1, FALSE, 22, FALSE },
    { { 2560, 1440 }, { { 1280, 800 } }, 1, TRUE, 0, FALSE },
    { { 2560, 1440 }, { { 0, 0 } }, 0, FALSE, 10, FALSE },
    { { 10000, 1 }, { { 1280, 800 } }, 1, FALSE, 6, TRUE, { 0, 0, 10000, 1 }, { 1280, 1 } },
};

int main(void)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        const FIT_CASE *Case = &Cases[i];
        RECT Source;
        SIZE Target;
        BOOL Reduced = UserFitWallpaper(Case->Tile, Case->Style, Case->Image, Case->Monitors, Case->Count, &Source, &Target);

        HOST_CHECK_MSG(Reduced == Case->Reduced, "case %u: reduced %d", (unsigned)i, (int)Reduced);
        if (!Reduced || !Case->Reduced)
            continue;
        HOST_CHECK_MSG(RtlEqualMemory(&Source, &Case->Source, sizeof(Source)), "case %u: source (%d,%d)-(%d,%d)", (unsigned)i,
                       (int)Source.left, (int)Source.top, (int)Source.right, (int)Source.bottom);
        HOST_CHECK_MSG(RtlEqualMemory(&Target, &Case->Target, sizeof(Target)), "case %u: target %dx%d", (unsigned)i,
                       (int)Target.cx, (int)Target.cy);
    }
    return HOST_CHECK_DONE();
}
