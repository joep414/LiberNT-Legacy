
add_win16_module(compobj.dll16
    MAIN_MODULE ole32.dll
    SOURCES
        compobj.c
    LIBS uuid
    IMPORTS ole32 advapi32
    IMPORTS16 krnl386)
