host_c_test(NAME win32k.display_layout SOURCE t_display_layout.c COMPONENT win32k)
host_c_test(NAME win32k.lost_monitor SOURCE t_lost_monitor.c COMPONENT win32k)
host_c_test(NAME win32k.returning_monitor SOURCE t_returning_monitor.c COMPONENT win32k)
host_c_test(NAME win32k.attach_display_failure SOURCE t_attach_display_failure.c COMPONENT win32k)
host_c_test(NAME win32k.display_join SOURCE t_display_join.c COMPONENT win32k)
host_c_test(NAME win32k.new_display_mode SOURCE t_new_display_mode.c COMPONENT win32k)
host_c_test(NAME win32k.firmware_mode SOURCE t_firmware_mode.c COMPONENT win32k)
host_c_test(NAME win32k.display_paths SOURCE t_display_paths.c COMPONENT user32)
host_c_test(NAME win32k.display_info_calls SOURCE t_display_info_calls.c COMPONENT user32)
host_c_test(NAME win32k.find_cursor_icon SOURCE t_find_cursor_icon.c COMPONENT win32k)
host_c_test(NAME win32k.input_wait_lock SOURCE t_input_wait_lock.c COMPONENT win32k
            SOURCES ${REACTOS_HOST_SOURCE_ROOT}/subsystems/win/win32k/user/ntuser/msgqueue.c
                    ${REACTOS_HOST_SOURCE_ROOT}/subsystems/win/win32k/user/ntuser/message.c
                    ${REACTOS_HOST_SOURCE_ROOT}/subsystems/win/win32k/user/ntuser/cursoricon.c)
host_c_test(NAME win32k.desktop_open_trace SOURCE t_desktop_open_trace.c COMPONENT win32k)
host_c_test(NAME win32k.display_settings_type SOURCE t_display_settings_type.c COMPONENT win32k)
host_c_test(NAME win32k.change_display_settings_partial SOURCE t_change_display_settings_partial.c COMPONENT win32k)
host_c_test(NAME win32k.boot_display_window SOURCE t_boot_display_window.c COMPONENT win32k)
host_c_test(NAME win32k.region_count SOURCE t_region_count.c COMPONENT win32k)
host_c_test(NAME win32k.debug_channels SOURCE t_debug_channels.c COMPONENT win32k
    OPTIONS -fsanitize=pointer-overflow -fno-sanitize-recover=pointer-overflow
    LIBS -fsanitize=pointer-overflow)
host_c_test(NAME win32k.rle_delta SOURCE t_rle_delta.c COMPONENT win32k
    OPTIONS -fsanitize=address,undefined -fno-sanitize-recover=undefined
    LIBS -fsanitize=address,undefined)
host_c_test(NAME win32k.dib_color_table SOURCE t_dib_color_table.c COMPONENT win32k
    OPTIONS -fsanitize=address -fno-omit-frame-pointer
    LIBS -fsanitize=address)
host_c_test(NAME win32k.dde_post_data SOURCE t_dde_post_data.c COMPONENT win32k
    OPTIONS -fsanitize=address -fno-omit-frame-pointer
    LIBS -fsanitize=address)
host_c_test(NAME win32k.text_break SOURCE t_text_break.c COMPONENT win32k
    OPTIONS -Wno-incompatible-pointer-types)
host_c_test(NAME win32k.system_menu_bar SOURCE t_system_menu_bar.c COMPONENT win32k)
host_c_test(NAME win32k.desktop_assistance_key SOURCE t_desktop_assistance_key.c COMPONENT win32k)
host_c_test(NAME win32k.copybits_overlap SOURCE t_copybits_overlap.c COMPONENT win32k)
host_c_test(NAME win32k.clip_empty SOURCE t_clip_empty.c COMPONENT win32k)
host_c_test(NAME win32k.eng_synchronize SOURCE t_eng_synchronize.c COMPONENT win32k)
host_c_test(NAME win32k.eng_managed_surface SOURCE t_eng_managed_surface.c COMPONENT win32k)
host_c_test(NAME win32k.driver_blits SOURCE t_driver_blits.c COMPONENT win32k)
host_c_test(NAME win32k.eng_sort SOURCE t_eng_sort.c COMPONENT win32k)
host_c_test(NAME win32k.text_out SOURCE t_text_out.c COMPONENT win32k)
host_c_test(NAME win32k.glyph_run SOURCE t_glyph_run.c COMPONENT win32k)
host_c_test(NAME win32k.gradient_rect SOURCE t_gradient_rect.c COMPONENT win32k)
host_c_test(NAME win32k.path_draw SOURCE t_path_draw.c COMPONENT win32k)
host_c_test(NAME win32k.polygon_fill SOURCE t_polygon_fill.c COMPONENT win32k)
host_c_test(NAME win32k.display_lock_order SOURCE t_display_lock_order.c COMPONENT win32k)
host_c_test(NAME win32k.directdraw_device SOURCE t_directdraw_device.c COMPONENT win32k)
host_c_test(NAME win32k.directdraw_object SOURCE t_directdraw_object.c COMPONENT win32k)
host_c_test(NAME win32k.video_memory SOURCE t_video_memory.c COMPONENT win32k)
host_c_test(NAME win32k.pointer_damage SOURCE t_pointer_damage.c COMPONENT win32k)
host_c_test(NAME win32k.pointer_mask SOURCE t_pointer_mask.c COMPONENT win32k)
host_c_test(NAME win32k.realize_palette SOURCE t_realize_palette.c COMPONENT win32k)
host_c_test(NAME win32k.nearest_color SOURCE t_nearest_color.c COMPONENT win32k)
host_c_test(NAME win32k.dib_flip SOURCE t_dib_flip.c COMPONENT win32k)
host_c_test(NAME win32k.brush_palette SOURCE t_brush_palette.c COMPONENT win32k)
host_c_test(NAME win32k.brush_topdown SOURCE t_brush_topdown.c COMPONENT win32k)
host_c_test(NAME win32k.blend_over_pixel SOURCE t_blend_over_pixel.c COMPONENT win32k)
host_c_test(NAME win32k.wallpaper_device_bitmap SOURCE t_wallpaper_device_bitmap.c COMPONENT win32k)
host_c_test(NAME win32k.wallpaper_copy SOURCE t_wallpaper_copy.c COMPONENT win32k)
host_c_test(NAME win32k.device_bitmap_bits SOURCE t_device_bitmap_bits.c COMPONENT win32k)
host_c_test(NAME win32k.solid_areas SOURCE t_solid_areas.c COMPONENT win32k)
host_c_test(NAME win32k.surface_change SOURCE t_surface_change.c COMPONENT win32k)
host_c_test(NAME win32k.dc_color_adjustment SOURCE t_dc_color_adjustment.c COMPONENT win32k)
host_c_test(NAME win32k.surface_cleanup SOURCE t_surface_cleanup.c COMPONENT win32k)
host_c_test(NAME win32k.rejected_device_bitmap SOURCE t_rejected_device_bitmap.c COMPONENT win32k)
host_c_test(NAME win32k.wallpaper_fit SOURCE t_wallpaper_fit.c COMPONENT user32)
host_c_test(NAME win32k.desktop_paint_stack SOURCE t_desktop_paint_stack.c COMPONENT win32k)
host_c_test(NAME win32k.desktop_version_clip SOURCE t_desktop_version_clip.c COMPONENT win32k)
host_c_test(NAME win32k.desktop_text SOURCE t_desktop_text.c COMPONENT win32k)
host_c_test(NAME win32k.desktop_paint_area SOURCE t_desktop_paint_area.c COMPONENT win32k)
host_c_test(NAME win32k.desktop_paint_rects SOURCE t_desktop_paint_rects.c COMPONENT win32k)
host_c_test(NAME win32k.desktop_paint_direct SOURCE t_desktop_paint_direct.c COMPONENT win32k)
host_c_test(NAME win32k.display_hold SOURCE t_display_hold.c COMPONENT win32k)
host_c_test(NAME win32k.save_bits SOURCE t_save_bits.c COMPONENT win32k)
host_c_test(NAME win32k.init_video SOURCE t_init_video.c COMPONENT win32k)
host_c_test(NAME win32k.base_video_retry SOURCE t_base_video_retry.c COMPONENT win32k)

set(DdrawSurface ${REACTOS_HOST_SOURCE_ROOT}/dll/directx/wine/ddraw/surface.c)
set(Wined3dHeader ${REACTOS_HOST_SOURCE_ROOT}/sdk/include/wine/wined3d.h)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${DdrawSurface} ${Wined3dHeader})
file(READ ${DdrawSurface} SurfaceText)
string(FIND "${SurfaceText}" "static HRESULT ddraw_surface_hal_flip(" FlipStart)
string(SUBSTRING "${SurfaceText}" ${FlipStart} -1 FlipText)
string(FIND "${FlipText}" "\n/* FRAPS hooks IDirectDrawSurface::Flip" FlipLength)
string(SUBSTRING "${FlipText}" 0 ${FlipLength} FlipText)
string(FIND "${SurfaceText}" "static HRESULT ddraw_surface_hal_map_system(" BltStart)
string(SUBSTRING "${SurfaceText}" ${BltStart} -1 BltText)
string(FIND "${BltText}" "static HRESULT ddraw_surface_blt(" BltLength)
string(SUBSTRING "${BltText}" 0 ${BltLength} BltText)
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/ddraw_surface_hal.inc "${FlipText}\n${BltText}")
file(STRINGS ${Wined3dHeader} Wined3dFlags REGEX "^#define WINED3D_(BLT|MAP)_[A-Za-z0-9_]+[ \t]+0x")
string(REPLACE ";" "\n" Wined3dFlags "${Wined3dFlags}")
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/wined3d_flags.inc "${Wined3dFlags}\n")
host_c_test(NAME win32k.directdraw_hal SOURCE t_directdraw_hal.c COMPONENT win32k INCLUDES ${CMAKE_CURRENT_BINARY_DIR})
host_c_test(NAME win32k.vga_display SOURCE t_vga_display.c COMPONENT framebuf)
host_c_test(NAME win32k.win_space_hotkey SOURCE t_win_space_hotkey.c COMPONENT win32k)
host_c_test(NAME win32k.keyboard_layout_filter SOURCE t_keyboard_layout_filter.c COMPONENT win32k)
host_c_test(NAME win32k.printscreen_snap SOURCE t_printscreen_snap.c COMPONENT win32k)
host_c_test(NAME win32k.video_callout SOURCE t_video_callout.c COMPONENT win32k)
host_c_test(NAME win32k.user_handle_table SOURCE t_user_handle_table.c COMPONENT win32k)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/mouse_accel_code.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/subsystems/win/win32k/user/ntuser/mouse.c
    BLOCKS "#define MOUSE_CURVE_POINTS" "static LONGLONG gMouseAccelRemainder"
    FUNCTIONS IntMouseAccelApplyGain IntApplyMouseAcceleration)
add_executable(win32k_mouse_accel t_mouse_accel.c ${CMAKE_CURRENT_BINARY_DIR}/mouse_accel_code.h)
target_compile_options(win32k_mouse_accel PRIVATE -std=gnu11 -g -O1 -Wall -fsanitize=undefined -fno-sanitize-recover=undefined
                       -fno-omit-frame-pointer)
target_link_options(win32k_mouse_accel PRIVATE -fsanitize=undefined)
target_include_directories(win32k_mouse_accel PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME win32k.mouse_accel COMMAND win32k_mouse_accel)
set_tests_properties(win32k.mouse_accel PROPERTIES TIMEOUT 30)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/glyph_advance_types.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/subsystems/win/win32k/gdi/ntgdi/font.h
    BLOCKS "typedef struct _FONT_ASPECT" "} FONT_CACHE_ENTRY")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/glyph_advance_code.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/subsystems/win/win32k/gdi/ntgdi/freetype.c
    BLOCKS "#define FONT_CACHE_BUCKETS" "static PFONT_CACHE_ENTRY g_FontCacheBuckets"
           "#define ADVANCE_CACHE_SIZE" "static ADVANCE_CACHE_ENTRY g_AdvanceCache"
    FUNCTIONS RemoveCachedEntry RemoveCacheEntries IntGetHash IntIsSameGlyph IntFindGlyphCache IntGetRealGlyphAdvance)
add_executable(win32k_glyph_advance t_glyph_advance.c ${CMAKE_CURRENT_BINARY_DIR}/glyph_advance_types.h
    ${CMAKE_CURRENT_BINARY_DIR}/glyph_advance_code.h)
target_compile_options(win32k_glyph_advance PRIVATE -std=gnu11 -g -O1 -Wall -fms-extensions)
target_include_directories(win32k_glyph_advance PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME win32k.glyph_advance COMMAND win32k_glyph_advance)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/font_family_lookup_types.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/subsystems/win/win32k/gdi/eng/engobjects.h
    BLOCKS "typedef struct _SHARED_FACE_CACHE" "} SHARED_FACE_CACHE" "typedef struct _FONT_SIZE" "} FONT_SIZE"
           "typedef struct _SHARED_FACE {" "} SHARED_FACE,")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/font_family_lookup_code.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/subsystems/win/win32k/gdi/ntgdi/freetype.c
    FUNCTIONS IntCacheSecondFamilyName IntFontMatchesSecondFamilyName IntGetFontNameStart IntFontHasName
              GetFontFamilyInfoForList)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/font_size_request_code.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/subsystems/win/win32k/gdi/ntgdi/freetype.c
    FUNCTIONS IntRequestFontSize IntRequestFontSizeEx)
foreach(_test font_family_lookup font_size_request)
    add_executable(win32k_${_test} t_${_test}.c ${CMAKE_CURRENT_BINARY_DIR}/${_test}_code.h
        ${CMAKE_CURRENT_BINARY_DIR}/font_family_lookup_types.h)
    target_compile_options(win32k_${_test} PRIVATE -std=gnu11 -g -O1 -Wall -fshort-wchar)
    target_include_directories(win32k_${_test} PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
    add_test(NAME win32k.${_test} COMMAND win32k_${_test})
endforeach()

host_extract(${CMAKE_CURRENT_BINARY_DIR}/text_metrics_lock_freetype.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/subsystems/win/win32k/gdi/ntgdi/freetype.c
    FUNCTIONS IntGetOutlineTextMetricsScaled ftGdiGetTextMetricsW)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/text_metrics_lock_font.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/subsystems/win/win32k/gdi/ntgdi/font.c
    FUNCTIONS NtGdiGetOutlineTextMetricsInternalW)
add_executable(win32k_text_metrics_lock t_text_metrics_lock.c ${CMAKE_CURRENT_BINARY_DIR}/text_metrics_lock_freetype.h
    ${CMAKE_CURRENT_BINARY_DIR}/text_metrics_lock_font.h)
target_compile_options(win32k_text_metrics_lock PRIVATE -std=gnu11 -g -O1 -Wall)
target_include_directories(win32k_text_metrics_lock PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME win32k.text_metrics_lock COMMAND win32k_text_metrics_lock)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/glyph_index_types.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/subsystems/win/win32k/gdi/ntgdi/font.h
    BLOCKS "typedef struct _FONT_ASPECT" "} FONT_CACHE_ENTRY")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/glyph_index_code.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/subsystems/win/win32k/gdi/ntgdi/freetype.c
    BLOCKS "#define ADVANCE_CACHE_SIZE" "static GLYPH_INDEX_ENTRY g_GlyphIndexCache"
    FUNCTIONS face_has_symbol_charmap get_glyph_index_symbol get_glyph_index RemoveGlyphIndices SharedFace_Release
              IntGetHash IntIsSameGlyph IntGetRealGlyphAdvance)
add_executable(win32k_glyph_index t_glyph_index.c ${CMAKE_CURRENT_BINARY_DIR}/glyph_index_types.h
    ${CMAKE_CURRENT_BINARY_DIR}/glyph_index_code.h)
target_compile_options(win32k_glyph_index PRIVATE -std=gnu11 -g -O1 -Wall -fms-extensions)
target_include_directories(win32k_glyph_index PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME win32k.glyph_index COMMAND win32k_glyph_index)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/floatobj_shift.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/subsystems/win/win32k/gdi/eng/floatobj.h
    FUNCTIONS FLOATOBJ_GetFix FLOATOBJ_IsLong)
add_executable(win32k_floatobj_shift t_floatobj_shift.c ${CMAKE_CURRENT_BINARY_DIR}/floatobj_shift.h)
target_compile_options(win32k_floatobj_shift PRIVATE -std=gnu11 -g -O1 -Wall -fsanitize=undefined -fno-sanitize-recover=undefined)
target_link_options(win32k_floatobj_shift PRIVATE -fsanitize=undefined)
target_include_directories(win32k_floatobj_shift PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
foreach(_case is_long fix fix_tiny)
    add_test(NAME win32k.floatobj_shift_${_case} COMMAND win32k_floatobj_shift ${_case})
endforeach()

include(CheckCSourceCompiles)
set(CMAKE_REQUIRED_FLAGS -m32)
check_c_source_compiles("#include <stdio.h>\nint main(void) { return puts(\"\"); }" HOST_CC_BUILDS_M32)
unset(CMAKE_REQUIRED_FLAGS)
if(HOST_CC_BUILDS_M32)
    enable_language(ASM)
    set(_floatobj ${REACTOS_HOST_SOURCE_ROOT}/subsystems/win/win32k/gdi/eng)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_floatobj}/i386/floatobj.S)
    file(READ ${_floatobj}/i386/floatobj.S _asm)
    string(REGEX REPLACE "@[0-9]+" "" _asm "${_asm}")
    file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/floatobj_host.S "${_asm}")
    host_extract(${CMAKE_CURRENT_BINARY_DIR}/floatobj_compare.h SOURCE ${_floatobj}/floatobj.h
        FUNCTIONS FLOATOBJ_bConvertToLong FLOATOBJ_bRoundToLong)
    add_executable(win32k_floatobj_compare t_floatobj_compare.c ${CMAKE_CURRENT_BINARY_DIR}/floatobj_compare.h
        ${CMAKE_CURRENT_BINARY_DIR}/floatobj_host.S)
    target_compile_definitions(win32k_floatobj_compare PRIVATE $<$<COMPILE_LANGUAGE:ASM>:_M_IX86>)
    target_compile_options(win32k_floatobj_compare PRIVATE -m32 -g $<$<COMPILE_LANGUAGE:C>:-std=gnu11> $<$<COMPILE_LANGUAGE:C>:-Wall>)
    target_link_options(win32k_floatobj_compare PRIVATE -m32)
    target_link_libraries(win32k_floatobj_compare PRIVATE m)
    target_include_directories(win32k_floatobj_compare PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${REACTOS_HOST_SOURCE_ROOT}/sdk/include/asm)
    foreach(_case compare round)
        add_test(NAME win32k.floatobj_${_case} COMMAND win32k_floatobj_compare ${_case})
    endforeach()
endif()

host_extract(${CMAKE_CURRENT_BINARY_DIR}/font_replay_code.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/subsystems/win/win32k/gdi/ntgdi/freetype.c
    BLOCKS "#define FONT_MATCH_CACHE_SIZE" "static ULONG g_FontMatchNext"
    FUNCTIONS FindBestFontFromList)
add_executable(font_replay t_font_replay.c ${CMAKE_CURRENT_BINARY_DIR}/font_replay_code.h)
target_include_directories(font_replay PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME win32k.font_match_replay COMMAND font_replay)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/wow64_pointer_info_code.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/wow64win/user.c
    BLOCKS "    POINTER_INPUT_TYPE pointerType" "} POINTER_PEN_INFO32"
    FUNCTIONS get_pointer_info_sizes put_pointer_info wow64_NtUserGetPointerInfoList)
host_c_test(NAME win32k.wow64_pointer_info SOURCE t_wow64_pointer_info.c COMPONENT user32
    SOURCES ${CMAKE_CURRENT_BINARY_DIR}/wow64_pointer_info_code.h INCLUDES ${CMAKE_CURRENT_BINARY_DIR})
