#
# PROJECT:     LiberNT Intel Quark legacy GPIO driver
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Intel Quark legacy GPIO driver build rules
# COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
#

add_library(quarklgpio MODULE quarklgpio.c quarklgpio.rc)
set_module_type(quarklgpio kmdfdriver)
target_link_libraries(quarklgpio msgpioclxstub wdmsec libcntpr ${PSEH_LIB})
add_importlibs(quarklgpio ntoskrnl hal)
add_cd_file(TARGET quarklgpio DESTINATION reactos/system32/drivers FOR all)
add_driver_inf(quarklgpio quarklgpio.inf)
