# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Direct3D and DirectDraw runtime tests
# COPYRIGHT:   Copyright 2026 LiberNT

set(RuntimeDefines WIN32_LEAN_AND_MEAN DECLSPEC_HOTPATCH= WINE_NO_TRACE_MSGS WINE_NO_DEBUG_MSGS)
host_c_test(NAME wined3d.no3d_caps SOURCE t_no3d_caps.c COMPONENT d3dwine DEFINES ${RuntimeDefines})
host_c_test(NAME wined3d.d3d9_device_types SOURCE t_d3d9_device_types.c COMPONENT d3d9 DEFINES ${RuntimeDefines})
host_c_test(NAME wined3d.d3d8_device_types SOURCE t_d3d8_device_types.c COMPONENT d3d8 DEFINES ${RuntimeDefines})
host_c_test(NAME wined3d.ddraw_init SOURCE t_ddraw_init.c COMPONENT ddraw DEFINES ${RuntimeDefines})
