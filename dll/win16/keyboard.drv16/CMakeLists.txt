
add_win16_module(keyboard.drv16
    SOURCES
        keyboard.c
    IMPORTS user32
    IMPORTS16 krnl386)
