
include_directories(
    ${REACTOS_SOURCE_DIR}/modules/rostests/apitests/include
    ${REACTOS_SOURCE_DIR}/drivers/bus/pci)

list(APPEND SOURCE
    BootDisplay.c
    BridgeVga.c
    testlist.c)

add_executable(pci_unittest ${SOURCE})
set_module_type(pci_unittest win32cui)
add_importlibs(pci_unittest msvcrt kernel32 ntdll)
add_rostests_file(TARGET pci_unittest)
