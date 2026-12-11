
include_directories(
    ${REACTOS_SOURCE_DIR}/modules/rostests/apitests/include
    ${REACTOS_SOURCE_DIR}/drivers/directx/dxgkrnl)

list(APPEND SOURCE
    XddmFallback.c
    testlist.c)

add_executable(dxgkrnl_unittest ${SOURCE})
set_module_type(dxgkrnl_unittest win32cui)
add_importlibs(dxgkrnl_unittest msvcrt kernel32 ntdll)
add_rostests_file(TARGET dxgkrnl_unittest)
