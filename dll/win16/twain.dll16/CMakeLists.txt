
add_win16_module(twain.dll16
    MAIN_MODULE twain_32.dll
    SOURCES
        twain.c
    IMPORTS16 krnl386)
