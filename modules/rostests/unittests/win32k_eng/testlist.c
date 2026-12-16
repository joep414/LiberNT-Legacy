#define STANDALONE
#include <apitest.h>

extern void func_DeviceBitmapPolicy(void);
extern void func_DisplayModel(void);

const struct test winetest_testlist[] =
{
    { "DeviceBitmapPolicy", func_DeviceBitmapPolicy },
    { "DisplayModel", func_DisplayModel },
    { 0, 0 }
};
