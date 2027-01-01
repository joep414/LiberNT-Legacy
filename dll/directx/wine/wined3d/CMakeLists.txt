add_definitions(
    -D_USE_MATH_DEFINES
    -DUSE_WIN32_OPENGL
    -DI64_MAX=_I64_MAX
    -Dcopysignf=_copysignf)

# We name this d3dwine.dll, because the VirtualBox additions ship with a custom wined3d.dll.
spec2def(d3dwine.dll wined3d.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    adapter_gl.c
    adapter_vk.c
    buffer.c
    patch.c
    context.c
    context_gl.c
    context_vk.c
    cs.c
    decoder.c
    device.c
    directx.c
    ffp_gl.c
    ffp_hlsl.c
    gl_compat.c
    glsl_shader.c
    palette.c
    query.c
    resource.c
    sampler.c
    shader.c
    shader_sm1.c
    shader_sm4.c
    shader_spirv.c
    stateblock.c
    surface.c
    swapchain.c
    texture.c
    texture_gl.c
    texture_vk.c
    utils.c
    vertexdeclaration.c
    view.c
    wined3d_main.c
    precomp.h)

add_library(d3dwine MODULE
    ${SOURCE}
    resource.rc
    version.rc
    ${CMAKE_CURRENT_BINARY_DIR}/d3dwine.def)

target_compile_definitions(d3dwine PRIVATE LIBERNT_WINE_WDDM)
target_sources(d3dwine PRIVATE
    adapter_xddm.c
    reactos_wddm.c
    xddm_kernel.c
    xddm_mipmap.c
    xddm_program.c
    xddm_sample.c
    xddm_shadow.c
    xddm_simd.c
    xddm_state.c
    xddm_stream.c
    xddm_vertex.c)
set_source_files_properties(adapter_xddm.c xddm_kernel.c xddm_mipmap.c xddm_program.c xddm_sample.c xddm_shadow.c xddm_simd.c xddm_state.c xddm_stream.c xddm_vertex.c PROPERTIES
    SKIP_PRECOMPILE_HEADERS ON)
if((ARCH STREQUAL "i386" OR ARCH STREQUAL "amd64") AND NOT MSVC)
    target_compile_definitions(d3dwine PRIVATE XDDM_SIMD_VERSIONS)
    target_sources(d3dwine PRIVATE xddm_3dnow.c xddm_sse.c xddm_sse2.c)
    set_source_files_properties(xddm_3dnow.c xddm_sse.c xddm_sse2.c PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    set_source_files_properties(xddm_sse.c PROPERTIES COMPILE_OPTIONS "-msse;-mfpmath=sse")
    set_source_files_properties(xddm_sse2.c PROPERTIES COMPILE_OPTIONS "-msse2;-mfpmath=sse")
endif()
set_property(SOURCE xddm_kernel.c APPEND PROPERTY INCLUDE_DIRECTORIES
    ${LIBERNT_SOURCE_DIR}/subsystems/win/win32k/include)
set_source_files_properties(reactos_wddm.c PROPERTIES
    COMPILE_OPTIONS "-UDXGKDDI_INTERFACE_VERSION;-DDXGKDDI_INTERFACE_VERSION=0x11007")

set_module_type(d3dwine win32dll)
target_link_libraries(d3dwine wine vkd3d dxguid dx10guid uuid)
add_importlibs(d3dwine user32 opengl32 gdi32 win32u advapi32 msvcrt kernel32 ntdll)
add_dependencies(d3dwine d3d_idl_headers)
add_pch(d3dwine precomp.h SOURCE)
add_cd_file(TARGET d3dwine DESTINATION libernt/system32 FOR all)
set_wine_module_FIXME(d3dwine) # CORE-5743: No ARRAY_SIZE


if(MSVC)
    remove_target_compile_option(d3dwine "/we4098")
    remove_target_compile_option(d3dwine "/we4312")
endif()
