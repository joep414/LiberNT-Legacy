spec2def(imapi2.dll imapi2.spec)

add_library(imapi2 MODULE
    disc_master.c
    disc_recorder.c
    main.c
    ${CMAKE_CURRENT_BINARY_DIR}/imapi2.def
    ${CMAKE_CURRENT_BINARY_DIR}/imapi2_stubs.c)
add_idl_reg_scripts(imapi2 regtypelib imapi2_tlb.idl)
set_module_type(imapi2 win32dll)
target_compile_definitions(imapi2 PRIVATE __WINESRC__)
target_link_libraries(imapi2 uuid wine wine_dll_register)
add_importlibs(imapi2 oleaut32 ole32 msvcrt kernel32 ntdll)
add_dependencies(imapi2 psdk stdole2)
add_cd_file(TARGET imapi2 DESTINATION libernt/system32 FOR all)
set_wine_module(imapi2)
