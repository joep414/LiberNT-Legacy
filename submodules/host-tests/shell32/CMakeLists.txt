#[=[
PROJECT:     LiberNT host tests
LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
PURPOSE:     Build the shell32 host tests
COPYRIGHT:   Copyright 2026 LiberNT
]=]

enable_language(CXX)

host_c_test(NAME shell32.icon_lock SOURCE t_icon_lock.cpp
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/submodules/host-tests/explorer/include ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/atl ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/shell32
    DEFINES _ATL_NO_EXCEPTIONS UNICODE _UNICODE
    OPTIONS -fno-access-control)

host_c_test(NAME shell32.background_icons SOURCE t_background_icons.cpp
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/submodules/host-tests/explorer/include ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/atl ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/shell32
    DEFINES _ATL_NO_EXCEPTIONS UNICODE _UNICODE)
# The socket headers collide with those of the host
host_c_test(NAME shell32.copy_move_menu SOURCE t_copy_move_menu.cpp
    SOURCES ../shelllink/guids.c ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/uuid/undoc.c
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/submodules/host-tests/explorer/include ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/atl
             ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/shell32 ${LIBERNT_HOST_SOURCE_ROOT}/base/shell/shellframe
    DEFINES _ATL_NO_EXCEPTIONS UNICODE _UNICODE _WINSOCKAPI_ _WINSOCK2API_
    OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)

host_c_test(NAME shell32.default_context_menu SOURCE t_default_context_menu.cpp
    SOURCES ../shelllink/guids.c ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/uuid/undoc.c
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/submodules/host-tests/explorer/include ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/atl
             ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/shell32 ${LIBERNT_HOST_SOURCE_ROOT}/base/shell/shellframe
    DEFINES _ATL_NO_EXCEPTIONS UNICODE _UNICODE _WINSOCKAPI_ _WINSOCK2API_
    OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)

host_c_test(NAME shell32.data_object SOURCE t_data_object.cpp
    SOURCES ../shelllink/guids.c ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/uuid/undoc.c
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/submodules/host-tests/explorer/include ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/atl
             ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/shell32
    DEFINES _ATL_NO_EXCEPTIONS UNICODE _UNICODE _WINSOCKAPI_ _WINSOCK2API_
    OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)

host_c_test(NAME shell32.change_ticket SOURCE t_change_ticket.cpp COMPONENT shell32
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/submodules/host-tests/explorer/include ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/atl
    DEFINES _ATL_NO_EXCEPTIONS UNICODE _UNICODE OPTIONS -fno-access-control)

host_c_test(NAME shell32.desktop_icon_places SOURCE t_desktop_icon_places.cpp COMPONENT shell32
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/submodules/host-tests/explorer/include ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/atl
    DEFINES _ATL_NO_EXCEPTIONS UNICODE _UNICODE OPTIONS -fno-access-control)

host_c_test(NAME shell32.class_creation SOURCE t_class_creation.c SOURCES ../shelllink/guids.c
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/shell32 ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/shell32/wine
             ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
    DEFINES _WINSOCKAPI_ _WINSOCK2API_ UNICODE _UNICODE)

set(DesktopBrowser ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/shell32/shelldesktop/CDesktopBrowser.cpp)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/wallpaper_state.h SOURCE ${DesktopBrowser}
    BLOCKS "    int m_Monitors" "    PDESKTOP_VOLUMES m_Volumes;")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/wallpaper_depth.h SOURCE ${DesktopBrowser}
    FUNCTIONS CDesktopBrowser::_NoteMonitors CDesktopBrowser::_ReloadWallpaper)
host_c_test(NAME shell32.wallpaper_depth SOURCE t_wallpaper_depth.cpp
    SOURCES ${CMAKE_CURRENT_BINARY_DIR}/wallpaper_state.h ${CMAKE_CURRENT_BINARY_DIR}/wallpaper_depth.h
    INCLUDES ${CMAKE_CURRENT_BINARY_DIR} DEFINES UNICODE _UNICODE __u_char_defined _SYS_SELECT_H __timeval_defined)
set(DesktopVolumes ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/shell32/shelldesktop/volumes.cpp)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/volume_types.h SOURCE ${DesktopVolumes}
    BLOCKS "static const GUID DesktopVolumeInterface" "static const GUID DesktopMediaRemoval" "struct _DESKTOP_VOLUMES" "}")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/volume_media.h SOURCE ${DesktopVolumes}
    FUNCTIONS DesktopVolumeTarget DesktopVolumeBroadcast DesktopVolumeOpenDevice DesktopVolumeWatchDrive DesktopVolumeForgetMedia
              DesktopVolumesWatchMedia DesktopVolumeAnnounceMedia DesktopVolumeScan DesktopVolumeMediaChange DesktopVolumeChange)
host_c_test(NAME shell32.volume_media SOURCE t_volume_media.cpp
    SOURCES ${CMAKE_CURRENT_BINARY_DIR}/volume_types.h ${CMAKE_CURRENT_BINARY_DIR}/volume_media.h
    INCLUDES ${CMAKE_CURRENT_BINARY_DIR} DEFINES UNICODE _UNICODE __u_char_defined _SYS_SELECT_H __timeval_defined)

set(DefView ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/shell32/CDefView.cpp)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/computer_tile_type.h SOURCE ${DefView}
    BLOCKS "    struct COMPUTER_TILE" "    }")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/computer_tile.h SOURCE ${DefView}
    BLOCKS "const CDefView::COMPUTER_TILE *CDefView::GetComputerTile" "}")
host_c_test(NAME shell32.computer_tile SOURCE t_computer_tile.cpp
    SOURCES ${CMAKE_CURRENT_BINARY_DIR}/computer_tile_type.h ${CMAKE_CURRENT_BINARY_DIR}/computer_tile.h
    INCLUDES ${CMAKE_CURRENT_BINARY_DIR} ${LIBERNT_HOST_SOURCE_ROOT}/submodules/host-tests/explorer/include
             ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/atl
    DEFINES _ATL_NO_EXCEPTIONS UNICODE _UNICODE __u_char_defined _SYS_SELECT_H __timeval_defined)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/drive_label.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/windows.storage/folders/CDrivesFolder.cpp
    FUNCTIONS GetDriveLabel)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/empty_message.h SOURCE ${DefView}
    FUNCTIONS CDefView::GetEmptyMessage)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/drive_columns.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/windows.storage/folders/CDrivesFolder.cpp
    FUNCTIONS GetDriveSpace CDrivesFolder::GetDetailsOf)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/drive_compare.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/windows.storage/folders/CDrivesFolder.cpp
    BLOCKS "        case IDS_SHV_COLUMN_DISK_CAPACITY:" "        }")
host_c_test(NAME shell32.drive_columns SOURCE t_drive_columns.cpp
    SOURCES ${CMAKE_CURRENT_BINARY_DIR}/drive_columns.h ${CMAKE_CURRENT_BINARY_DIR}/drive_compare.h
    INCLUDES ${CMAKE_CURRENT_BINARY_DIR} DEFINES UNICODE _UNICODE __u_char_defined _SYS_SELECT_H __timeval_defined)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/view_media.h SOURCE ${DefView}
    FUNCTIONS CDefView::OnMediaChange)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/frame_media.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/explorerframe/cabinet/window.cpp
    FUNCTIONS CCabinetWindow::RenameMediaTabs)
host_c_test(NAME shell32.media_windows SOURCE t_media_windows.cpp
    SOURCES ${CMAKE_CURRENT_BINARY_DIR}/view_media.h ${CMAKE_CURRENT_BINARY_DIR}/frame_media.h
    INCLUDES ${CMAKE_CURRENT_BINARY_DIR} DEFINES UNICODE _UNICODE __u_char_defined _SYS_SELECT_H __timeval_defined)

host_c_test(NAME shell32.empty_drive SOURCE t_empty_drive.cpp
    SOURCES ${CMAKE_CURRENT_BINARY_DIR}/drive_label.h ${CMAKE_CURRENT_BINARY_DIR}/empty_message.h
    INCLUDES ${CMAKE_CURRENT_BINARY_DIR} DEFINES UNICODE _UNICODE __u_char_defined _SYS_SELECT_H __timeval_defined)
