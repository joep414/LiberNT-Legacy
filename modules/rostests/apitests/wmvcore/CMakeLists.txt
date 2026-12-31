
list(APPEND SOURCE
    MediaAttributes.c
    Mp3Reader.c
    ReaderOwner.c
    WMIsContentProtected.c
    testlist.c)

add_executable(wmvcore_apitest
    ${SOURCE}
    rsrc.rc)

set_source_files_properties(rsrc.rc PROPERTIES OBJECT_DEPENDS
    "${LIBERNT_SOURCE_DIR}/media/sounds/notice.mp3;${LIBERNT_SOURCE_DIR}/modules/rostests/winetests/wmvcore/test.wmv")
target_link_libraries(wmvcore_apitest uuid strmiids)
set_module_type(wmvcore_apitest win32cui)
add_importlibs(wmvcore_apitest wmvcore ole32 user32 msvcrt kernel32 ntdll)
add_dependencies(wmvcore_apitest dxsdk)
add_rostests_file(TARGET wmvcore_apitest)
