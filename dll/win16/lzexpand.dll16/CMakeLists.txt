
add_win16_module(lzexpand.dll16
    MAIN_MODULE lz32.dll
    SOURCES
        lzexpand.c
    IMPORTS lz32
    IMPORTS16 krnl386)
