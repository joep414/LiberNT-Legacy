#
# PROJECT:     LiberNT DMap direct memory mapper
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     DMap direct memory mapper build rules
# COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
#

add_library(dmap MODULE dmap.c dmap.rc)
set_module_type(dmap kmdfdriver)
target_link_libraries(dmap libcntpr ${PSEH_LIB})
add_importlibs(dmap ntoskrnl hal)
add_cd_file(TARGET dmap DESTINATION reactos/system32/drivers FOR all)
add_driver_inf(dmap dmap.inf)
