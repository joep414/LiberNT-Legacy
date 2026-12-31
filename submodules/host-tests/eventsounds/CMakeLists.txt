# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Tests of the components that play the sounds of the sound scheme
# COPYRIGHT:   Copyright 2026 LiberNT

enable_language(CXX)

set(Root "${LIBERNT_HOST_SOURCE_ROOT}")
set(Out "${CMAKE_CURRENT_BINARY_DIR}")
host_extract(${Out}/device.inc SOURCE ${Root}/dll/shellext/stobject/hotplug.cpp
    BLOCKS "typedef enum _HOTPLUG_STATE" "} HOTPLUG_STATE" "typedef struct _HOTPLUG_DEVICE" "} HOTPLUG_DEVICE"
           "static CSimpleArray<HOTPLUG_DEVICE>" "static CSimpleArray<HOTPLUG_DEVICE>"
    FUNCTIONS HotplugGetState HotplugIsPartOfParent HotplugTrackDevice HotplugFinishScan)
host_extract(${Out}/battery.inc SOURCE ${Root}/dll/shellext/stobject/power.cpp FUNCTIONS Power_GetAlarmSound)
host_extract(${Out}/balloon.inc SOURCE ${Root}/base/shell/explorer/syspager.cpp
    FUNCTIONS PlayBalloonSound? CBalloonQueue::ShowPlasma CBalloonQueue::Show)
host_extract(${Out}/toast.inc SOURCE ${Root}/dll/win32/wpnapps/presenter.c FUNCTIONS sound_event_exists? play_audio)
host_extract(${Out}/navigation.inc SOURCE ${Root}/dll/win32/explorerframe/cabinet/window.cpp
    FUNCTIONS CCabinetWindow::OnNavigationPending)
host_extract(${Out}/crash.inc SOURCE ${Root}/base/system/werfault/werfault.c FUNCTIONS WerpPromptCrash)
host_extract(${Out}/print.inc SOURCE ${Root}/subsystems/win/win32k/printing/providers/localspl/jobs.c
    FUNCTIONS _PlayCompletionSound? LocalSetJob)

foreach(Test device battery balloon toast navigation crash print)
    add_executable(eventsounds_${Test} t_${Test}.cpp ${Out}/${Test}.inc)
    target_include_directories(eventsounds_${Test} PRIVATE ${Out} ${HOSTWDK_DIR}/include)
    target_compile_options(eventsounds_${Test} PRIVATE -std=gnu++17 -Wall -g -O1 -fsanitize=address,undefined
        -fno-sanitize-recover=undefined -fno-omit-frame-pointer)
    target_link_options(eventsounds_${Test} PRIVATE -fsanitize=address,undefined)
    add_test(NAME eventsounds.${Test} COMMAND eventsounds_${Test})
    set_tests_properties(eventsounds.${Test} PROPERTIES TIMEOUT 20)
endforeach()
