include_directories(
    ${REACTOS_SOURCE_DIR}/modules/rostests/apitests/include
    ${REACTOS_SOURCE_DIR}/drivers/network/dd/stmac)

list(APPEND SOURCE
    StmacHardware.c
    testlist.c)

add_executable(stmac_unittest ${SOURCE})
set_module_type(stmac_unittest win32cui)
add_importlibs(stmac_unittest msvcrt kernel32 ntdll)
add_rostests_file(TARGET stmac_unittest)
