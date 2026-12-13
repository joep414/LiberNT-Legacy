include_directories(
    ${REACTOS_SOURCE_DIR}/modules/rostests/apitests/include
    ${REACTOS_SOURCE_DIR}/drivers/platform/dmap)

list(APPEND SOURCE
    DmapNames.c
    testlist.c)

add_executable(dmap_unittest ${SOURCE})
set_module_type(dmap_unittest win32cui)
add_importlibs(dmap_unittest msvcrt kernel32 ntdll)
add_rostests_file(TARGET dmap_unittest)
