
add_win16_module(ole2disp.dll16
    MAIN_MODULE oleaut32.dll
    SOURCES
        ole2disp.c
    IMPORTS16 krnl386)
