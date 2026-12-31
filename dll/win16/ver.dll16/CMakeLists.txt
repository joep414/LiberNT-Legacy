
add_win16_module(ver.dll16
    MAIN_MODULE version.dll
    SOURCES
        version.c
    IMPORTS version lz32
    IMPORTS16 krnl386)
