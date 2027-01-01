# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Direct3D and DirectDraw runtime tests
# COPYRIGHT:   Copyright 2026 LiberNT

set(RuntimeDefines WIN32_LEAN_AND_MEAN DECLSPEC_HOTPATCH= WINE_NO_TRACE_MSGS WINE_NO_DEBUG_MSGS)
host_c_test(NAME wined3d.no3d_caps SOURCE t_no3d_caps.c COMPONENT d3dwine DEFINES ${RuntimeDefines})
host_c_test(NAME wined3d.adapter_choice SOURCE t_adapter_choice.c COMPONENT d3dwine DEFINES ${RuntimeDefines})
host_c_test(NAME wined3d.d3d9_device_types SOURCE t_d3d9_device_types.c COMPONENT d3d9 DEFINES ${RuntimeDefines})
host_c_test(NAME wined3d.d3d8_device_types SOURCE t_d3d8_device_types.c COMPONENT d3d8 DEFINES ${RuntimeDefines})
host_c_test(NAME wined3d.ddraw_init SOURCE t_ddraw_init.c COMPONENT ddraw DEFINES ${RuntimeDefines})
host_c_test(NAME wined3d.ddraw_scene SOURCE t_ddraw_scene.c COMPONENT ddraw DEFINES ${RuntimeDefines})
host_c_test(NAME wined3d.ddraw_palette SOURCE t_ddraw_palette.c COMPONENT ddraw DEFINES ${RuntimeDefines})
host_c_test(NAME wined3d.ddraw_display_mode SOURCE t_ddraw_display_mode.c COMPONENT ddraw DEFINES ${RuntimeDefines}
    SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/ddraw/utils.c)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/ddraw_surface_create.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/ddraw/surface.c
    FUNCTIONS is_render_target wined3d_resource_desc_from_ddraw ddraw_surface_sysmem_pitch ddraw_texture_init)
host_c_test(NAME wined3d.ddraw_surface_create SOURCE t_ddraw_surface_create.c COMPONENT ddraw DEFINES ${RuntimeDefines}
    SOURCES ${CMAKE_CURRENT_BINARY_DIR}/ddraw_surface_create.h ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/ddraw/utils.c
    INCLUDES ${CMAKE_CURRENT_BINARY_DIR})
host_c_test(NAME wined3d.output_mode SOURCE t_output_mode.c COMPONENT d3dwine DEFINES ${RuntimeDefines})
host_c_test(NAME wined3d.patch SOURCE t_patch.c COMPONENT d3dwine DEFINES ${RuntimeDefines})
host_c_test(NAME wined3d.xddm_stream SOURCE t_xddm_stream.c COMPONENT d3dwine DEFINES ${RuntimeDefines})
host_c_test(NAME wined3d.xddm_vertex SOURCE t_xddm_vertex.c COMPONENT d3dwine DEFINES ${RuntimeDefines}
    SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/wined3d/xddm_stream.c
        ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/wined3d/xddm_program.c
        ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/wined3d/shader_sm1.c LIBS m)
host_c_test(NAME wined3d.xddm_state SOURCE t_xddm_state.c COMPONENT d3dwine DEFINES ${RuntimeDefines}
    SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/wined3d/xddm_stream.c LIBS m)
host_c_test(NAME wined3d.xddm_program SOURCE t_xddm_program.c COMPONENT d3dwine DEFINES ${RuntimeDefines}
    SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/wined3d/shader_sm1.c LIBS m)
host_c_test(NAME wined3d.stateblock SOURCE t_stateblock.c COMPONENT d3dwine DEFINES ${RuntimeDefines} LIBS m)
host_c_test(NAME wined3d.xddm_mipmap SOURCE t_xddm_mipmap.c COMPONENT d3dwine DEFINES ${RuntimeDefines} XDDM_SIMD_VERSIONS LIBS m)
host_c_test(NAME wined3d.xddm_sample SOURCE t_xddm_sample.c COMPONENT d3dwine DEFINES ${RuntimeDefines}
    SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/wined3d/utils.c LIBS m)
host_c_test(NAME wined3d.xddm_simd SOURCE t_xddm_simd.c COMPONENT d3dwine DEFINES ${RuntimeDefines} XDDM_SIMD_VERSIONS
    SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/wined3d/shader_sm1.c
        ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/wined3d/xddm_3dnow.c
        ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/wined3d/xddm_program.c
        ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/wined3d/xddm_sample.c
        ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/wined3d/xddm_sse.c
        ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/wined3d/xddm_sse2.c
        ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/wined3d/xddm_stream.c
        ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/wined3d/xddm_vertex.c LIBS m)
host_c_test(NAME wined3d.xddm_kernel SOURCE t_xddm_kernel.c COMPONENT d3dwine DEFINES ${RuntimeDefines}
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/include)
host_c_test(NAME wined3d.xddm_shadow SOURCE t_xddm_shadow.c COMPONENT d3dwine DEFINES ${RuntimeDefines})
host_c_test(NAME wined3d.buffer_changes SOURCE t_buffer_changes.c COMPONENT d3dwine DEFINES ${RuntimeDefines})
if(TARGET wined3d_buffer_changes)
    target_compile_options(wined3d_buffer_changes PRIVATE -ffunction-sections -fdata-sections)
    target_link_options(wined3d_buffer_changes PRIVATE -Wl,--gc-sections)
endif()
host_c_test(NAME wined3d.check_format SOURCE t_check_format.c COMPONENT d3dwine DEFINES ${RuntimeDefines}
    SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/wined3d/utils.c LIBS m)
if(TARGET wined3d_check_format)
    target_compile_options(wined3d_check_format PRIVATE -ffunction-sections -fdata-sections)
    target_link_options(wined3d_check_format PRIVATE -Wl,--gc-sections)
endif()
host_c_test(NAME wined3d.adapter_xddm SOURCE t_adapter_xddm.c COMPONENT d3dwine DEFINES ${RuntimeDefines}
    SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/wined3d/patch.c
        ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/wined3d/query.c
        ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/wined3d/resource.c
        ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/wined3d/texture.c
        ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/wined3d/utils.c
        ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/wined3d/xddm_mipmap.c
        ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/wined3d/xddm_sample.c
        ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/wined3d/xddm_shadow.c
        ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/wined3d/xddm_stream.c LIBS m)
host_c_test(NAME wined3d.shader_version SOURCE t_shader_version.c COMPONENT d3dwine DEFINES ${RuntimeDefines} stricmp=strcasecmp
    SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/wined3d/shader_sm1.c LIBS m)
