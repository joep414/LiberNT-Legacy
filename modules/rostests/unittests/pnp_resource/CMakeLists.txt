
include_directories(
    ${REACTOS_SOURCE_DIR}/modules/rostests/apitests/include
    ${REACTOS_SOURCE_DIR}/ntos/io/pnpmgr)

list(APPEND SOURCE
    ClaimBlocks.c
    LegacyRanges.c
    testlist.c)

add_executable(pnp_resource_unittest ${SOURCE})
set_module_type(pnp_resource_unittest win32cui)
add_importlibs(pnp_resource_unittest msvcrt kernel32 ntdll)
add_rostests_file(TARGET pnp_resource_unittest)
