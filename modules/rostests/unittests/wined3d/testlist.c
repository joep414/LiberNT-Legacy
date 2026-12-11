#define STANDALONE
#include <apitest.h>

extern void func_XddmOutputs(void);

const struct test winetest_testlist[] =
{
    { "XddmOutputs", func_XddmOutputs },
    { 0, 0 }
};
