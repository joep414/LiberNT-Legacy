
add_win16_module(sound.drv16
    MAIN_MODULE winmm.dll
    SOURCES
        sound.c
    IMPORTS16 krnl386)
