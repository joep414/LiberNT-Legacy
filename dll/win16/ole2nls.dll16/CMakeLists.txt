
add_win16_module(ole2nls.dll16
    MAIN_MODULE ole32.dll
    SOURCES
        ole2nls.c
    IMPORTS16 krnl386)
