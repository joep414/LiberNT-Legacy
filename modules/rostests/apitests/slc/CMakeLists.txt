
list(APPEND SOURCE
    SLGetWindowsInformation.c
    testlist.c)

add_executable(slc_apitest ${SOURCE})
set_module_type(slc_apitest win32cui)
add_importlibs(slc_apitest msvcrt user32 kernel32 ntdll)
add_rostests_file(TARGET slc_apitest)
