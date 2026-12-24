# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Exercise the console window drawing and the console host input
# COPYRIGHT:   Copyright 2026 LiberNT

set(update "${CMAKE_CURRENT_BINARY_DIR}/update_window.h")
host_extract("${update}" SOURCE "${REACTOS_HOST_SOURCE_ROOT}/base/system/conhost/window.c"
    FUNCTIONS update_mem_dc draw_stale_rows update_window)
add_executable(conhost_shown_rows t_shown_rows.c "${update}")
target_compile_options(conhost_shown_rows PRIVATE -std=gnu11 -g -Wall -Wno-sign-compare -Wno-unused-value
                       -Wno-unused-variable -fsanitize=address,undefined -fno-sanitize-recover=undefined)
target_link_options(conhost_shown_rows PRIVATE -fsanitize=address,undefined)
target_include_directories(conhost_shown_rows PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${HOSTWDK_DIR}/include")
add_test(NAME conhost.shown_rows COMMAND conhost_shown_rows)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/win32_input.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/base/system/conhost/conhost.c
    FUNCTIONS parse_win32_input)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/win32_input_limit.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/base/system/conhost/conhost.h
    BLOCKS "#define WIN32_INPUT_MAX_LENGTH" "#define WIN32_INPUT_MAX_LENGTH")
host_c_test(NAME conhost.win32_input SOURCE t_win32_input.c INCLUDES ${CMAKE_CURRENT_BINARY_DIR}
    SOURCES ${CMAKE_CURRENT_BINARY_DIR}/win32_input.h ${CMAKE_CURRENT_BINARY_DIR}/win32_input_limit.h)
