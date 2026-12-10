
include_directories(
    ${REACTOS_SOURCE_DIR}/modules/rostests/apitests/include
    ${REACTOS_SOURCE_DIR}/ntos/ke/i386)

list(APPEND SOURCE
    PentiumLockErrata.c
    FreezeOwner.c
    testlist.c)

add_executable(ke_i386_unittest ${SOURCE})
set_module_type(ke_i386_unittest win32cui)
add_importlibs(ke_i386_unittest msvcrt kernel32 ntdll)
add_rostests_file(TARGET ke_i386_unittest)
