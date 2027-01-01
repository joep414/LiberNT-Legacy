# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     GDI+ host tests
# COPYRIGHT:   Copyright 2026 LiberNT
host_c_test(NAME gdiplus.bitmap_read SOURCE t_bitmap_read.c COMPONENT gdiplus OPTIONS -ftrivial-auto-var-init=pattern)
host_c_test(NAME gdiplus.bitmap_sample SOURCE t_bitmap_sample.c COMPONENT gdiplus LIBS m)

host_c_test(NAME gdiplus.metafile_counts SOURCE t_metafile_counts.c
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/gdiplus ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
    DEFINES __WINESRC__ _USE_MATH_DEFINES _WINSOCK2API_ _WINSOCKAPI_)

host_c_test(NAME gdiplus.blank_line SOURCE t_blank_line.c
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/gdiplus ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
    DEFINES __WINESRC__ _USE_MATH_DEFINES _WINSOCK2API_ _WINSOCKAPI_ LIBS m)

host_c_test(NAME gdiplus.scaler SOURCE t_scaler.c INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/gdiplus
    DEFINES _WINSOCK2API_ _WINSOCKAPI_ LIBS m
    OPTIONS -Wall -Wextra -Werror -Wno-unused-parameter -Wno-missing-field-initializers)
if(TARGET gdiplus_scaler)
    target_compile_options(gdiplus_scaler PRIVATE -O2 -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(gdiplus_scaler PRIVATE -fsanitize=address,undefined)
endif()

set(blend "${CMAKE_CURRENT_BINARY_DIR}/printer_blend.h")
host_extract("${blend}" SOURCE "${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/gdiplus/graphics.c"
    FUNCTIONS blend_32bppARGB blend_32bppPARGB? alpha_blend_hdc_pixels)
host_c_test(NAME gdiplus.printer_blend SOURCE t_printer_blend.c SOURCES "${blend}"
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/gdiplus "${CMAKE_CURRENT_BINARY_DIR}"
    DEFINES _WINSOCK2API_ _WINSOCKAPI_
    OPTIONS -Wall -Wextra -Werror -Wno-unused-parameter -Wno-missing-field-initializers -Wno-sign-compare)

host_c_test(NAME gdiplus.driver_scale SOURCE t_driver_scale.c INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/gdiplus
    DEFINES _WINSOCK2API_ _WINSOCKAPI_ LIBS m
    OPTIONS -Wall -Wextra -Werror -Wno-unused-parameter -Wno-missing-field-initializers)

set(bitmap "${CMAKE_CURRENT_BINARY_DIR}/blend_bitmap.h")
host_extract("${bitmap}" SOURCE "${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/gdiplus/graphics.c"
    FUNCTIONS acquire_blend_bitmap release_blend_bitmap)
host_c_test(NAME gdiplus.blend_bitmap SOURCE t_blend_bitmap.c SOURCES "${bitmap}"
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/gdiplus "${CMAKE_CURRENT_BINARY_DIR}"
    DEFINES _WINSOCK2API_ _WINSOCKAPI_
    OPTIONS -Wall -Wextra -Werror -Wno-unused-parameter -Wno-missing-field-initializers -Wno-sign-compare)

