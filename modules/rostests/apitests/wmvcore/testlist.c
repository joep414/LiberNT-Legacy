#define STANDALONE
#include <apitest.h>

extern void func_MediaAttributes(void);
extern void func_Mp3Reader(void);
extern void func_ReaderOwner(void);
extern void func_WMIsContentProtected(void);

const struct test winetest_testlist[] =
{
    { "MediaAttributes", func_MediaAttributes },
    { "Mp3Reader", func_Mp3Reader },
    { "ReaderOwner", func_ReaderOwner },
    { "WMIsContentProtected", func_WMIsContentProtected },
    { 0, 0 }
};
