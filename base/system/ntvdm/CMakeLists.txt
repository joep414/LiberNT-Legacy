# Runs 16-bit Windows programs, which carry their code in data segments, so the image must not ask for NX
add_executable(ntvdm ntvdm.c ntvdm.rc)
set_module_type(ntvdm win32gui UNICODE)
target_link_options(ntvdm PRIVATE -Wl,--disable-nxcompat)
add_importlibs(ntvdm user32 advapi32 msvcrt kernel32 ntdll)
add_cd_file(TARGET ntvdm DESTINATION libernt/system32 FOR all)
