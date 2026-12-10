
include_directories(
    ${REACTOS_SOURCE_DIR}/modules/rostests/apitests/include
    ${REACTOS_SOURCE_DIR}/bootloader/include)

list(APPEND SOURCE
    StartupProfiles.c
    testlist.c)

add_executable(bootstartup_unittest ${SOURCE})
set_module_type(bootstartup_unittest win32cui)
add_importlibs(bootstartup_unittest msvcrt kernel32 ntdll)
add_rostests_file(TARGET bootstartup_unittest)
