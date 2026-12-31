
list(APPEND SOURCE
    DiscMaster.c
    DiscMaster2.c
    testlist.c)

add_executable(imapi_apitest ${SOURCE})
target_link_libraries(imapi_apitest uuid)
set_module_type(imapi_apitest win32cui)
add_importlibs(imapi_apitest oleaut32 ole32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET imapi_apitest)
add_dependencies(imapi_apitest psdk)
