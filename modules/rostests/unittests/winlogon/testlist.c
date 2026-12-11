#define STANDALONE
#include <apitest.h>

extern void func_CompositorStart(void);

const struct test winetest_testlist[] =
{
    { "CompositorStart", func_CompositorStart },
    { 0, 0 }
};
