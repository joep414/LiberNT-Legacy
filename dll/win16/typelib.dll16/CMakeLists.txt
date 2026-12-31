
add_win16_module(typelib.dll16
    MAIN_MODULE oleaut32.dll
    SOURCES
        typelib.c
    IMPORTS oleaut32 advapi32
    IMPORTS16 krnl386)
