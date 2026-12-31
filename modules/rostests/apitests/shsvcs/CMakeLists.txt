
list(APPEND SOURCE
    CreateHardwareEventMoniker.c
    testlist.c)

add_executable(shsvcs_apitest ${SOURCE})
target_link_libraries(shsvcs_apitest uuid)
set_module_type(shsvcs_apitest win32cui)
add_importlibs(shsvcs_apitest ole32 user32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET shsvcs_apitest)
