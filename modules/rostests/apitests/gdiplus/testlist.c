#define STANDALONE
#include <apitest.h>

extern void func_AntialiasFill(void);
extern void func_AntialiasPixelOffset(void);
extern void func_BitmapScale(void);
extern void func_ClearTypeText(void);
extern void func_EncoderParameters(void);
extern void func_FillPixels(void);
extern void func_FlattenPath(void);
extern void func_FlattenPathNoTolerance(void);
extern void func_FontFamilyLookup(void);
extern void func_FontFamilyName(void);
extern void func_MetafileRecordCount(void);
extern void func_GdiDibPalette(void);
extern void func_PenPixels(void);
extern void func_PenUnit(void);
extern void func_ScaleOnScreen(void);
extern void func_ScalePixels(void);
extern void func_SourceCopyLines(void);
extern void func_WidenPath(void);

const struct test winetest_testlist[] =
{
    { "AntialiasFill", func_AntialiasFill },
    { "AntialiasPixelOffset", func_AntialiasPixelOffset },
    { "BitmapScale", func_BitmapScale },
    { "ClearTypeText", func_ClearTypeText },
    { "EncoderParameters", func_EncoderParameters },
    { "FillPixels", func_FillPixels },
    { "FlattenPath", func_FlattenPath },
    { "FlattenPathNoTolerance", func_FlattenPathNoTolerance },
    { "FontFamilyLookup", func_FontFamilyLookup },
    { "FontFamilyName", func_FontFamilyName },
    { "MetafileRecordCount", func_MetafileRecordCount },
    { "GdiDibPalette", func_GdiDibPalette },
    { "PenPixels", func_PenPixels },
    { "PenUnit", func_PenUnit },
    { "ScaleOnScreen", func_ScaleOnScreen },
    { "ScalePixels", func_ScalePixels },
    { "SourceCopyLines", func_SourceCopyLines },
    { "WidenPath", func_WidenPath },
    { 0, 0 }
};
