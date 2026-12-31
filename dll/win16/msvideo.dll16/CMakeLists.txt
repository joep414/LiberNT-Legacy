
add_win16_module(msvideo.dll16
    MAIN_MODULE msvfw32.dll
    SOURCES
        msvideo16.c
    IMPORTS msvfw32 version advapi32 user32
    IMPORTS16 krnl386)
