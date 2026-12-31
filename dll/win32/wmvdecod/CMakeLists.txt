
# The Windows Media Video decoder lives in msmpeg2vdec; applications load it by this name.
spec2def(wmvdecod.dll wmvdecod.spec)

add_library(wmvdecod MODULE ${CMAKE_CURRENT_BINARY_DIR}/wmvdecod.def)
set_target_properties(wmvdecod PROPERTIES LINKER_LANGUAGE C)
set_module_type(wmvdecod win32dll ENTRYPOINT 0)
add_dependencies(wmvdecod msmpeg2vdec)
add_cd_file(TARGET wmvdecod DESTINATION libernt/system32 FOR all)
