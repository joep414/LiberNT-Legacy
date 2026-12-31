
add_win16_module(winsock.dll16
    MAIN_MODULE ws2_32.dll
    SOURCES
        socket.c
    IMPORTS ws2_32 user32
    IMPORTS16 krnl386)
