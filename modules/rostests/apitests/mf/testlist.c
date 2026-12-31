#define STANDALONE
#include <apitest.h>

extern void func_Apartments(void);
extern void func_DecoderClasses(void);
extern void func_DecoderEnum(void);
extern void func_DecoderSurfaces(void);
extern void func_PMPSession(void);
extern void func_RendererClock(void);

const struct test winetest_testlist[] =
{
    { "Apartments", func_Apartments },
    { "DecoderClasses", func_DecoderClasses },
    { "DecoderEnum", func_DecoderEnum },
    { "DecoderSurfaces", func_DecoderSurfaces },
    { "PMPSession", func_PMPSession },
    { "RendererClock", func_RendererClock },
    { 0, 0 }
};
