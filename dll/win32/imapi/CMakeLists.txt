spec2def(imapi.dll imapi.spec)

add_library(imapi MODULE
    imapi.c
    imapi.rc
    ${CMAKE_CURRENT_BINARY_DIR}/imapi.def
    ${CMAKE_CURRENT_BINARY_DIR}/imapi_stubs.c)
add_idl_reg_scripts(imapi registry imapi_classes.idl)
set_source_files_properties(imapi.rc PROPERTIES OBJECT_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/imapi.rgs)
set_module_type(imapi win32dll)
target_compile_definitions(imapi PRIVATE __WINESRC__)
target_link_libraries(imapi uuid wine wine_dll_register)
add_importlibs(imapi ole32 msvcrt kernel32 ntdll)
add_dependencies(imapi psdk)
add_cd_file(TARGET imapi DESTINATION libernt/system32 FOR all)
set_wine_module(imapi)
