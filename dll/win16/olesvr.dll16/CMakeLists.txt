
add_win16_module(olesvr.dll16
    MAIN_MODULE olesvr32.dll
    SOURCES
        olesvr.c
    IMPORTS gdi32
    IMPORTS16 krnl386)
