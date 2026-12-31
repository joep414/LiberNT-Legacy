
add_win16_module(msacm.dll16
    MAIN_MODULE msacm32.dll
    SOURCES
        msacm.c
    IMPORTS msacm32
    IMPORTS16 krnl386)
