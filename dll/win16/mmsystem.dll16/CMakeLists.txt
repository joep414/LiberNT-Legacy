
add_win16_module(mmsystem.dll16
    MAIN_MODULE winmm.dll
    SOURCES
        driver.c
        mci16.c
        message16.c
        mmio16.c
        mmsystem.c
    IMPORTS winmm user32
    IMPORTS16 krnl386)
