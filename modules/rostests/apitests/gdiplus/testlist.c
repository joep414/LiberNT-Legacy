#define STANDALONE
#include <apitest.h>

extern void func_AntialiasPixelOffset(void);
extern void func_ClearTypeText(void);
extern void func_EncoderParameters(void);
extern void func_FontFamilyLookup(void);
extern void func_FontFamilyName(void);
extern void func_PenUnit(void);
extern void func_SourceCopyLines(void);

const struct test winetest_testlist[] =
{
    { "AntialiasPixelOffset", func_AntialiasPixelOffset },
    { "ClearTypeText", func_ClearTypeText },
    { "EncoderParameters", func_EncoderParameters },
    { "FontFamilyLookup", func_FontFamilyLookup },
    { "FontFamilyName", func_FontFamilyName },
    { "PenUnit", func_PenUnit },
    { "SourceCopyLines", func_SourceCopyLines },
    { 0, 0 }
};
