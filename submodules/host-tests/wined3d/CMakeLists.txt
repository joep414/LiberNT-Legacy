# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Direct3D and DirectDraw runtime tests
# COPYRIGHT:   Copyright 2026 LiberNT

set(RuntimeDefines WIN32_LEAN_AND_MEAN DECLSPEC_HOTPATCH= WINE_NO_TRACE_MSGS WINE_NO_DEBUG_MSGS)
host_c_test(NAME wined3d.no3d_caps SOURCE t_no3d_caps.c COMPONENT d3dwine DEFINES ${RuntimeDefines})
host_c_test(NAME wined3d.d3d9_device_types SOURCE t_d3d9_device_types.c COMPONENT d3d9 DEFINES ${RuntimeDefines})
host_c_test(NAME wined3d.d3d8_device_types SOURCE t_d3d8_device_types.c COMPONENT d3d8 DEFINES ${RuntimeDefines})
host_c_test(NAME wined3d.ddraw_init SOURCE t_ddraw_init.c COMPONENT ddraw DEFINES ${RuntimeDefines})
host_c_test(NAME wined3d.ddraw_palette SOURCE t_ddraw_palette.c COMPONENT ddraw DEFINES ${RuntimeDefines})
host_c_test(NAME wined3d.ddraw_display_mode SOURCE t_ddraw_display_mode.c COMPONENT ddraw DEFINES ${RuntimeDefines}
    SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/ddraw/utils.c)
host_c_test(NAME wined3d.output_mode SOURCE t_output_mode.c COMPONENT d3dwine DEFINES ${RuntimeDefines})
host_c_test(NAME wined3d.patch SOURCE t_patch.c COMPONENT d3dwine DEFINES ${RuntimeDefines})
host_c_test(NAME wined3d.check_format SOURCE t_check_format.c COMPONENT d3dwine DEFINES ${RuntimeDefines}
    SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/wined3d/utils.c LIBS m)
if(TARGET wined3d_check_format)
    target_compile_options(wined3d_check_format PRIVATE -ffunction-sections -fdata-sections)
    target_link_options(wined3d_check_format PRIVATE -Wl,--gc-sections)
endif()
host_c_test(NAME wined3d.shader_version SOURCE t_shader_version.c COMPONENT d3dwine DEFINES ${RuntimeDefines} stricmp=strcasecmp
    SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/wined3d/shader_sm1.c LIBS m)
