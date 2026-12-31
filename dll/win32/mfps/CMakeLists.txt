
add_definitions(-D__WINESRC__)
add_definitions(-DWINE_REGISTER_DLL -DPROXY_DELEGATION -DPROXY_CLSID=CLSID_PSFactoryBuffer)
spec2def(mfps.dll mfps.spec)
generate_idl_iids(mfps_evr.idl mfps_service.idl)

add_rpcproxy_files(
    mfps_evr.idl
    mfps_service.idl)

list(APPEND SOURCE
    ${CMAKE_CURRENT_BINARY_DIR}/mfps_evr_i.c
    ${CMAKE_CURRENT_BINARY_DIR}/mfps_service_i.c
    ${CMAKE_CURRENT_BINARY_DIR}/mfps_evr_p.c
    ${CMAKE_CURRENT_BINARY_DIR}/mfps_service_p.c
    ${CMAKE_CURRENT_BINARY_DIR}/proxy.dlldata.c)

add_library(mfps MODULE
    ${SOURCE}
    ${CMAKE_CURRENT_BINARY_DIR}/mfps.def)

set_module_type(mfps win32dll)
add_idl_reg_scripts(mfps registry
    mfps_evr.idl
    mfps_service.idl)
target_link_libraries(mfps uuid wine ${PSEH_LIB})
add_dependencies(mfps dxsdk)
add_importlibs(mfps rpcrt4 ole32 oleaut32 user32 gdi32 msvcrt kernel32 ntdll)
add_cd_file(TARGET mfps DESTINATION libernt/system32 FOR all)
