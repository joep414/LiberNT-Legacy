#define STANDALONE
#include <apitest.h>

extern void func_Environment(void);
extern void func_Profiles(void);
extern void func_Repaint(void);
extern void func_VtScreen(void);
extern void func_Win32Input(void);

const struct test winetest_testlist[] =
{
    { "Environment", func_Environment },
    { "Profiles", func_Profiles },
    { "Repaint", func_Repaint },
    { "VtScreen", func_VtScreen },
    { "Win32Input", func_Win32Input },
    { 0, 0 }
};
