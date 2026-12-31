#define STANDALONE
#include <apitest.h>

extern void func_CreateHardwareEventMoniker(void);

const struct test winetest_testlist[] =
{
    { "CreateHardwareEventMoniker", func_CreateHardwareEventMoniker },
    { 0, 0 }
};
