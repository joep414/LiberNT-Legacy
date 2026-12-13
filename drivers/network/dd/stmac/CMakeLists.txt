#
# PROJECT:     LiberNT Intel Quark Ethernet driver
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Intel Quark X1000 Ethernet miniport build rules
# COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
#

add_definitions(
    -DNDIS620_MINIPORT
    -DNDIS_MINIPORT_DRIVER
    -DNDIS_LEGACY_DRIVER=1
    -DNDIS_LEGACY_MINIPORT=1)

list(APPEND SOURCE
    stmac.c
    stmac.h
    stmachw.h)

add_library(stmac MODULE ${SOURCE} stmac.rc)
add_pch(stmac stmac.h SOURCE)
set_module_type(stmac kernelmodedriver)
add_importlibs(stmac ndis ntoskrnl hal)
add_cd_file(TARGET stmac DESTINATION reactos/system32/drivers NO_CAB FOR all)
add_driver_inf(stmac netstmac.inf)
