#define STANDALONE
#include <apitest.h>

extern void func_DiscMaster(void);
extern void func_DiscMaster2(void);

const struct test winetest_testlist[] =
{
    { "DiscMaster", func_DiscMaster },
    { "DiscMaster2", func_DiscMaster2 },
    { 0, 0 }
};
