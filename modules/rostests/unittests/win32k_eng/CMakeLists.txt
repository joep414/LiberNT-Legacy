
include_directories(
    ${REACTOS_SOURCE_DIR}/modules/rostests/apitests/include
    ${REACTOS_SOURCE_DIR}/subsystems/win/win32k/gdi/eng)

list(APPEND SOURCE
    DeviceBitmapPolicy.c
    DisplayModel.c
    testlist.c)

add_executable(win32k_eng_unittest ${SOURCE})
set_module_type(win32k_eng_unittest win32cui)
add_importlibs(win32k_eng_unittest msvcrt kernel32 ntdll)
add_rostests_file(TARGET win32k_eng_unittest)
