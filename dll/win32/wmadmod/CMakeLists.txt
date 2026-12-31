
# The Windows Media Audio decoder lives in msmpeg2vdec; applications load it by this name.
spec2def(wmadmod.dll wmadmod.spec)

add_library(wmadmod MODULE ${CMAKE_CURRENT_BINARY_DIR}/wmadmod.def)
set_target_properties(wmadmod PROPERTIES LINKER_LANGUAGE C)
set_module_type(wmadmod win32dll ENTRYPOINT 0)
add_dependencies(wmadmod msmpeg2vdec)
add_cd_file(TARGET wmadmod DESTINATION libernt/system32 FOR all)
