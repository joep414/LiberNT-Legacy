
add_win16_module(user.exe16
    MAIN_MODULE user32.dll
    HEAP 65520
    SOURCES
        bidi.c
        comm.c
        dialog.c
        hook.c
        message.c
        network.c
        user.c
        window.c
    IMPORTS mpr user32 gdi32
    IMPORTS16 krnl386)

target_compile_options(user16 PRIVATE -Wno-switch -Wno-constant-conversion)
