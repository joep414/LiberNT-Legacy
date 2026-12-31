
add_win16_module(olecli.dll16
    MAIN_MODULE olecli32.dll
    SOURCES
        olecli.c
    IMPORTS gdi32
    IMPORTS16 krnl386)
