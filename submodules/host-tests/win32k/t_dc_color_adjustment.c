/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Display drivers get a colour adjustment that changes nothing unless a program asks for one
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <win32k.h>
#include "subsystems/win/win32k/gdi/ntgdi/dclife.c"
#include <hostrt.h>

PMDEVOBJ gpmdev;
XCLIPOBJ gxcoTrivial;
HGDIOBJ StockObjects[NB_STOCK_OBJECTS];
PBRUSH pbrDefaultBrush;
HCOLORSPACE hStockColorSpace;

PREGION FASTCALL IntSysCreateRectpRgn(INT Left, INT Top, INT Right, INT Bottom)
{
    static REGION Region;

    return &Region;
}

VOID FASTCALL IntEngInitClipObj(XCLIPOBJ *Clip) { }
VOID FASTCALL UpdateVisRgn(PDC Dc) { }
VOID NTAPI EBRUSHOBJ_vInitFromDC(EBRUSHOBJ *Object, PBRUSH Brush, PDC Dc) { }
PPEN FASTCALL PEN_ShareLockPen(HPEN Pen) { return NULL; }
POBJ NTAPI GDIOBJ_ReferenceObjectByHandle(HGDIOBJ Handle, UCHAR Type) { return NULL; }
PGDIOBJ NTAPI GDIOBJ_ShareLockObj(HGDIOBJ Handle, DWORD Type) { return NULL; }

int
main(void)
{
    static const COLORADJUSTMENT Neutral =
    {
        sizeof(COLORADJUSTMENT), 0, ILLUMINANT_DEVICE_DEFAULT, 10000, 10000, 10000, REFERENCE_BLACK_MIN, REFERENCE_WHITE_MAX, 0, 0, 0, 0
    };
    static MDEVOBJ Devices;
    static PDEVOBJ Device;
    static DC Dc;

    gpmdev = &Devices;
    DC_vInitDc(&Dc, DCTYPE_MEMORY, &Device);
    HOST_CHECK(Dc.dclevel.ca.caSize == sizeof(COLORADJUSTMENT));
    HOST_CHECK_MSG(Dc.dclevel.ca.caRedGamma == 10000 && Dc.dclevel.ca.caGreenGamma == 10000 && Dc.dclevel.ca.caBlueGamma == 10000,
                   "the gamma is %u, %u, %u", Dc.dclevel.ca.caRedGamma, Dc.dclevel.ca.caGreenGamma, Dc.dclevel.ca.caBlueGamma);
    HOST_CHECK(!memcmp(&Dc.dclevel.ca, &Neutral, sizeof(Neutral)));
    return HOST_CHECK_DONE();
}
