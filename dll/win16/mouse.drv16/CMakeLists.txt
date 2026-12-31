
add_win16_module(mouse.drv16
    SOURCES
        mouse.c
    IMPORTS user32
    IMPORTS16 krnl386)
