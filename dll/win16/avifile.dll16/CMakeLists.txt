
add_win16_module(avifile.dll16
    MAIN_MODULE avifil32.dll
    SOURCES
        main.c
    IMPORTS avifil32
    IMPORTS16 krnl386)
