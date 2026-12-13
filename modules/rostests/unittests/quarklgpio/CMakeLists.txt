
include_directories(
    ${REACTOS_SOURCE_DIR}/modules/rostests/apitests/include
    ${REACTOS_SOURCE_DIR}/drivers/platform/quarklgpio)

list(APPEND SOURCE
    CompatInterface.c
    LegacyGpioPins.c
    testlist.c)

add_executable(quarklgpio_unittest ${SOURCE})
set_module_type(quarklgpio_unittest win32cui)
add_importlibs(quarklgpio_unittest msvcrt kernel32 ntdll)
add_rostests_file(TARGET quarklgpio_unittest)
