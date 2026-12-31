add_win16_module(winoldap.mod16
    PROGRAM
    SOURCES
        winoldap.c
    IMPORTS user32
    IMPORTS16 krnl386)
