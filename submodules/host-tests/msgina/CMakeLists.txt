# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Sign-in screen password decision host test
# COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>

add_executable(msgina_logonuser test.c ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/msgina/logonuser.c)
target_compile_options(msgina_logonuser PRIVATE -include ${CMAKE_CURRENT_SOURCE_DIR}/shim.h -Wall -Wextra -Werror)
add_test(NAME msgina.logonuser COMMAND msgina_logonuser)

set(flags "${CMAKE_CURRENT_BINARY_DIR}/registry_flags.h")
set(query "${CMAKE_CURRENT_BINARY_DIR}/registry_query.h")
set(wallpaper "${CMAKE_CURRENT_BINARY_DIR}/wallpaper.h")
host_extract("${flags}" SOURCE "${REACTOS_HOST_SOURCE_ROOT}/sdk/include/psdk/winreg.h"
    BLOCKS "#define RRF_RT_REG_NONE" "#define RRF_ZEROONFAILURE")
host_extract("${query}" SOURCE "${REACTOS_HOST_SOURCE_ROOT}/dll/win32/advapi32/reg/reg.c"
    FUNCTIONS RegpApplyRestrictions RegGetValueW)
host_extract("${wallpaper}" SOURCE "${REACTOS_HOST_SOURCE_ROOT}/dll/win32/msgina/logonui.cpp"
    FUNCTIONS WallpaperPath LockScreenUsesWallpaper)
add_executable(msgina_wallpaper t_wallpaper.c "${flags}" "${query}" "${wallpaper}")
target_include_directories(msgina_wallpaper PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_compile_options(msgina_wallpaper PRIVATE -Wall -Wextra -Werror)
add_test(NAME msgina.wallpaper COMMAND msgina_wallpaper)

set(logonui "${REACTOS_HOST_SOURCE_ROOT}/dll/win32/msgina/logonui.cpp")
set(buffers "${CMAKE_CURRENT_BINARY_DIR}/animation_buffers.h")
host_extract("${buffers}" SOURCE "${logonui}" FUNCTIONS AnimationBuffers)
add_executable(msgina_soft_backdrop t_soft_backdrop.c "${buffers}")
target_include_directories(msgina_soft_backdrop PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/msgina)
target_compile_options(msgina_soft_backdrop PRIVATE -O2 -Wall -Wextra -Werror)
add_test(NAME msgina.soft_backdrop COMMAND msgina_soft_backdrop)

set(actions "${CMAKE_CURRENT_BINARY_DIR}/winwlx_actions.h")
set(modes "${CMAKE_CURRENT_BINARY_DIR}/logonui_modes.h")
set(types "${CMAKE_CURRENT_BINARY_DIR}/backdrop_types.h")
set(release "${CMAKE_CURRENT_BINARY_DIR}/backdrop_release.h")
host_extract("${actions}" SOURCE "${REACTOS_HOST_SOURCE_ROOT}/sdk/include/psdk/winwlx.h"
    BLOCKS "#define WLX_SAS_ACTION_LOGON" "#define WLX_SAS_ACTION_SWITCH_CONSOLE")
host_extract("${modes}" SOURCE "${REACTOS_HOST_SOURCE_ROOT}/dll/win32/msgina/logonui.h"
    BLOCKS "typedef enum _LOGONUI_MODE" "} LOGONUI_MODE")
host_extract("${types}" SOURCE "${logonui}" BLOCKS "struct Backdrop" "}")
host_extract("${release}" SOURCE "${logonui}" FUNCTIONS BackdropsDone BackdropToKeep ReleaseSharp ReleaseBackdrop StoreSharp RestoreSharp
              ReleaseBackdrops BackdropCurrent)
add_executable(msgina_backdrop_release t_backdrop_release.c "${actions}" "${modes}" "${types}" "${release}")
target_include_directories(msgina_backdrop_release PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_compile_options(msgina_backdrop_release PRIVATE -Wall -Wextra -Werror)
add_test(NAME msgina.backdrop_release COMMAND msgina_backdrop_release)

set(desktop "${CMAKE_CURRENT_BINARY_DIR}/desktop_wallpaper.h")
host_extract("${desktop}" SOURCE "${logonui}" FUNCTIONS CopyDesktopWallpaper)
add_executable(msgina_desktop_wallpaper t_desktop_wallpaper.c "${desktop}")
target_include_directories(msgina_desktop_wallpaper PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_compile_options(msgina_desktop_wallpaper PRIVATE -Wall -Wextra -Werror)
add_test(NAME msgina.desktop_wallpaper COMMAND msgina_desktop_wallpaper)
