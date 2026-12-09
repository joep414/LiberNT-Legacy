include_directories(
    ${REACTOS_SOURCE_DIR}/modules/rostests/apitests/include
    ${REACTOS_SOURCE_DIR}/hal/halx86/apic)

list(APPEND SOURCE
    IcrBusy.c
    testlist.c)

add_executable(hal_apic_unittest ${SOURCE})
set_module_type(hal_apic_unittest win32cui)
add_importlibs(hal_apic_unittest msvcrt kernel32 ntdll)
add_rostests_file(TARGET hal_apic_unittest)
