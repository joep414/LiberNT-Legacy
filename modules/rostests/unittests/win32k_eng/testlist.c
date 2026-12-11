#define STANDALONE
#include <apitest.h>

extern void func_DisplayModel(void);

const struct test winetest_testlist[] =
{
    { "DisplayModel", func_DisplayModel },
    { 0, 0 }
};
