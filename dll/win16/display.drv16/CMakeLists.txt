
add_win16_module(display.drv16
    SOURCES
        display.c
    RESOURCES display.rc
    IMPORTS user32
    IMPORTS16 krnl386)
