# Runs the 32-bit engine of installers whose own launcher is a 16-bit program
add_executable(isetup isetup.c archive.c isetup.rc)
set_target_properties(isetup PROPERTIES OUTPUT_NAME setup)
set_module_type(isetup win32gui UNICODE)
add_importlibs(isetup user32 msvcrt kernel32 ntdll)
