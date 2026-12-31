#define STANDALONE
#include <apitest.h>

extern void func_Apartments(void);
extern void func_ClockTimers(void);
extern void func_DecoderClasses(void);
extern void func_DecoderEnum(void);
extern void func_DecoderSurfaces(void);
extern void func_NamedPropertyStore(void);
extern void func_NextTopology(void);
extern void func_OutputNodeType(void);
extern void func_PMPSession(void);
extern void func_RendererClock(void);
extern void func_Sequencer(void);
extern void func_SessionEnd(void);
extern void func_TeeNode(void);

const struct test winetest_testlist[] =
{
    { "Apartments", func_Apartments },
    { "ClockTimers", func_ClockTimers },
    { "DecoderClasses", func_DecoderClasses },
    { "DecoderEnum", func_DecoderEnum },
    { "DecoderSurfaces", func_DecoderSurfaces },
    { "NamedPropertyStore", func_NamedPropertyStore },
    { "NextTopology", func_NextTopology },
    { "OutputNodeType", func_OutputNodeType },
    { "PMPSession", func_PMPSession },
    { "RendererClock", func_RendererClock },
    { "Sequencer", func_Sequencer },
    { "SessionEnd", func_SessionEnd },
    { "TeeNode", func_TeeNode },
    { 0, 0 }
};
