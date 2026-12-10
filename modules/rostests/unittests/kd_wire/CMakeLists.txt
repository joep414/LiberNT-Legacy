
include_directories(
    ${REACTOS_SOURCE_DIR}/modules/rostests/apitests/include
    ${REACTOS_SOURCE_DIR}/ntos/kd64)

list(APPEND SOURCE
    ServiceResume.c
    WireAddresses.c
    testlist.c)

add_executable(kd_wire_unittest ${SOURCE})
set_module_type(kd_wire_unittest win32cui)
add_importlibs(kd_wire_unittest msvcrt kernel32 ntdll)
add_rostests_file(TARGET kd_wire_unittest)
