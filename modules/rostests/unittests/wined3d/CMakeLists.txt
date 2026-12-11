
include_directories(
    ${REACTOS_SOURCE_DIR}/modules/rostests/apitests/include
    ${REACTOS_SOURCE_DIR}/dll/directx/wine/wined3d)

list(APPEND SOURCE
    XddmOutputs.c
    testlist.c)

add_executable(wined3d_unittest ${SOURCE})
set_module_type(wined3d_unittest win32cui)
add_importlibs(wined3d_unittest msvcrt kernel32 ntdll)
add_rostests_file(TARGET wined3d_unittest)
