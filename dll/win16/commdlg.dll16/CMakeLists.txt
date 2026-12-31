
add_win16_module(commdlg.dll16
    MAIN_MODULE comdlg32.dll
    SOURCES
        colordlg.c
        filedlg.c
        finddlg.c
        fontdlg.c
        printdlg.c
    IMPORTS comdlg32 user32 gdi32
    IMPORTS16 krnl386)
