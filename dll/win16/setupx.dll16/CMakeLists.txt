
add_win16_module(setupx.dll16
    MAIN_MODULE setupapi.dll
    SOURCES
        devinst16.c
        infparse.c
        setupx_main.c
        virtcopy.c
    IMPORTS setupapi user32 advapi32
    IMPORTS16 krnl386)
