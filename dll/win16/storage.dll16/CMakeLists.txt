
add_win16_module(storage.dll16
    MAIN_MODULE ole32.dll
    SOURCES
        storage.c
    LIBS uuid
    IMPORTS ole32
    IMPORTS16 krnl386)
