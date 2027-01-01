# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Exercise the console window drawing and the console host input
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME conhost.win32_input SOURCE t_win32_input.c COMPONENT conhost)
set(update "${CMAKE_CURRENT_BINARY_DIR}/update_window.h")
host_extract("${update}" SOURCE "${LIBERNT_HOST_SOURCE_ROOT}/base/system/conhost/window.c"
    FUNCTIONS update_mem_dc draw_stale_rows update_window)
add_executable(conhost_shown_rows t_shown_rows.c "${update}")
target_compile_options(conhost_shown_rows PRIVATE -std=gnu11 -g -Wall -Wno-sign-compare -Wno-unused-value
                       -Wno-unused-variable -fsanitize=address,undefined -fno-sanitize-recover=undefined)
target_link_options(conhost_shown_rows PRIVATE -fsanitize=address,undefined)
target_include_directories(conhost_shown_rows PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${HOSTWDK_DIR}/include")
add_test(NAME conhost.shown_rows COMMAND conhost_shown_rows)
