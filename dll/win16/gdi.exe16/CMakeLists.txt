
add_win16_module(gdi.exe16
    MAIN_MODULE gdi32.dll
    HEAP 65520
    SOURCES
        bidi.c
        env.c
        gdi.c
        metafile.c
        printdrv.c
    IMPORTS user32 advapi32 gdi32
    IMPORTS16 krnl386)
