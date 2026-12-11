
include_directories(
    ${REACTOS_SOURCE_DIR}/modules/rostests/apitests/include
    ${REACTOS_SOURCE_DIR}/base/system/winlogon)

list(APPEND SOURCE
    CompositorStart.c
    testlist.c)

add_executable(winlogon_unittest ${SOURCE})
set_module_type(winlogon_unittest win32cui)
add_importlibs(winlogon_unittest msvcrt kernel32 ntdll)
add_rostests_file(TARGET winlogon_unittest)
