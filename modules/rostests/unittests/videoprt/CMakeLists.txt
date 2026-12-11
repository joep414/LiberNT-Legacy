
include_directories(
    ${REACTOS_SOURCE_DIR}/modules/rostests/apitests/include
    ${REACTOS_SOURCE_DIR}/subsystems/win/win32k/drivers/videoprt)

list(APPEND SOURCE
    AccessRangeTypes.c
    AdapterState.c
    FdoPnp.c
    InterruptSelection.c
    LegacyAccessRanges.c
    RomImage.c
    testlist.c)

add_executable(videoprt_unittest ${SOURCE})
set_module_type(videoprt_unittest win32cui)
add_importlibs(videoprt_unittest msvcrt kernel32 ntdll)
add_rostests_file(TARGET videoprt_unittest)
