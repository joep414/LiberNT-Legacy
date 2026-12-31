
add_win16_module(shell.dll16
    MAIN_MODULE shell32.dll
    SOURCES
        shell.c
    IMPORTS shell32 user32 gdi32 advapi32
    IMPORTS16 krnl386)
