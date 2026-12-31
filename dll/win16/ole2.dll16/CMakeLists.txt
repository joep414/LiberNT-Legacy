
add_win16_module(ole2.dll16
    MAIN_MODULE ole32.dll
    SOURCES
        memlockbytes.c
        ole2.c
    LIBS uuid
    IMPORTS ole32 user32 gdi32
    IMPORTS16 krnl386)
