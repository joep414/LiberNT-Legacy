#define STANDALONE
#include <apitest.h>

extern void func_SLGetWindowsInformation(void);

const struct test winetest_testlist[] =
{
    { "SLGetWindowsInformation", func_SLGetWindowsInformation },
    { 0, 0 }
};
