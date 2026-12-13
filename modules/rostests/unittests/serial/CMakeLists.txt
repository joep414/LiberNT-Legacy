
include_directories(
    ${REACTOS_SOURCE_DIR}/modules/rostests/apitests/include
    ${REACTOS_SOURCE_DIR}/drivers/serial/serial)

list(APPEND SOURCE
    UartRegisters.c
    testlist.c)

add_executable(serial_unittest ${SOURCE})
set_module_type(serial_unittest win32cui)
add_importlibs(serial_unittest msvcrt kernel32 ntdll)
add_rostests_file(TARGET serial_unittest)
