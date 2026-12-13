
include_directories(
    ${REACTOS_SOURCE_DIR}/modules/rostests/apitests/include
    ${REACTOS_SOURCE_DIR}/hal/halx86/include)

list(APPEND SOURCE
    KdPortSpace.c
    testlist.c)

add_executable(hal_kdport_unittest ${SOURCE})
set_module_type(hal_kdport_unittest win32cui)
add_importlibs(hal_kdport_unittest msvcrt kernel32 ntdll)
add_rostests_file(TARGET hal_kdport_unittest)
