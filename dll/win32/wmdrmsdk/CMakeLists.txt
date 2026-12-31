
spec2def(wmdrmsdk.dll wmdrmsdk.spec)

add_library(wmdrmsdk MODULE main.c version.rc ${CMAKE_CURRENT_BINARY_DIR}/wmdrmsdk.def)
set_module_type(wmdrmsdk win32dll ENTRYPOINT DllMain 12)
add_importlibs(wmdrmsdk msvcrt kernel32 ntdll)
add_cd_file(TARGET wmdrmsdk DESTINATION libernt/system32 FOR all)
