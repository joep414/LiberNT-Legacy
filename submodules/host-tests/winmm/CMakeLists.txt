# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     winmm's wave device map on a default device change (dll/win32/winmm/devmap.h, the code winmm.dll compiles), under ASan and UBSan
# COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>

host_c_test(NAME winmm.devmap SOURCE t_devmap.c OPTIONS -O1 -fsanitize=address,undefined -fno-omit-frame-pointer
    LIBS -fsanitize=address,undefined TIMEOUT 20)

host_c_test(NAME winmm.sound_format SOURCE t_sound_format.c
            DEFINES __WINESRC__ WINE_NO_TRACE_MSGS WINE_NO_DEBUG_MSGS _WINSOCK2API_ _WINSOCKAPI_
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/winmm ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
            OPTIONS -ffunction-sections -fdata-sections LIBS -Wl,--gc-sections)
host_c_test(NAME winmm.joystick_devices SOURCE t_joystick_devices.c
            DEFINES __WINESRC__ _WINSOCK2API_ _WINSOCKAPI_ DECLSPEC_HOTPATCH=
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/winmm ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
            OPTIONS -ffunction-sections -fdata-sections LIBS -Wl,--gc-sections)

foreach(WINMM_TEST soundfont synth synthqueue)
    add_executable(winmm_${WINMM_TEST} t_${WINMM_TEST}.c)
    target_include_directories(winmm_${WINMM_TEST} PRIVATE ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/wdmaud.drv)
    target_compile_options(winmm_${WINMM_TEST} PRIVATE -std=gnu11 -Wall -Wextra -g -O1 -fno-strict-aliasing
        -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer)
    target_link_options(winmm_${WINMM_TEST} PRIVATE -fsanitize=address,undefined)
    target_link_libraries(winmm_${WINMM_TEST} PRIVATE m)
    add_test(NAME winmm.${WINMM_TEST} COMMAND winmm_${WINMM_TEST})
    set_tests_properties(winmm.${WINMM_TEST} PROPERTIES TIMEOUT 60)
endforeach()

host_extract(${CMAKE_CURRENT_BINARY_DIR}/winmm_midistream_code.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/winmm/winmm.c
    BLOCKS "typedef struct WINE_MIDIStream {" "} WINE_MIDIStream;"
           "#define WINE_MSM_HEADER" "#define MSM_STATUS_PLAYING"
           "static struct wine_rb_tree wine_midi_streams;" "static struct wine_rb_tree wine_midi_streams;"
    FUNCTIONS wine_midi_stream_compare wine_midi_stream_allocate wine_midi_stream_free midiStreamOpen)
add_executable(winmm_midistream_open t_midistream_open.c ${CMAKE_CURRENT_BINARY_DIR}/winmm_midistream_code.h)
target_include_directories(winmm_midistream_open PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include)
target_compile_options(winmm_midistream_open PRIVATE -std=gnu11 -Wall -Wno-unused-function -g -O1 -fsanitize=address -fno-omit-frame-pointer)
target_link_options(winmm_midistream_open PRIVATE -fsanitize=address)
add_test(NAME winmm.midistream_open COMMAND winmm_midistream_open)
set_tests_properties(winmm.midistream_open PROPERTIES TIMEOUT 20)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/winmm_midimap_code.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/winmm/midimap/midimap.c
    BLOCKS "typedef struct tagMIDIOUTPORT" "} MIDIOUTPORT;"
           "typedef	struct tagMIDIMAPDATA" "} MIDIMAPDATA;"
           "static	BOOL	MIDIMAP_IsBadData(" "}"
           "static MIDIOUTPORT*	MIDIMAP_FirstUse(" "}"
           "static	DWORD	modData(" "}")
add_executable(winmm_midimap_running t_midimap_running.c ${CMAKE_CURRENT_BINARY_DIR}/winmm_midimap_code.h)
target_include_directories(winmm_midimap_running PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_compile_options(winmm_midimap_running PRIVATE -std=gnu11 -Wall -g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer)
target_link_options(winmm_midimap_running PRIVATE -fsanitize=address,undefined)
add_test(NAME winmm.midimap_running COMMAND winmm_midimap_running)
set_tests_properties(winmm.midimap_running PROPERTIES TIMEOUT 20)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/winmm_playsound_code.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/winmm/playsound.c
    FROM "typedef struct tagWINE_PLAYSOUND")
add_executable(winmm_playsound_scheme t_playsound_scheme.c ${CMAKE_CURRENT_BINARY_DIR}/winmm_playsound_code.h)
target_include_directories(winmm_playsound_scheme PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_compile_options(winmm_playsound_scheme PRIVATE -std=gnu11 -Wall -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=undefined
    -fno-omit-frame-pointer)
target_link_options(winmm_playsound_scheme PRIVATE -fsanitize=address,undefined)
add_test(NAME winmm.playsound_scheme COMMAND winmm_playsound_scheme)
set_tests_properties(winmm.playsound_scheme PROPERTIES TIMEOUT 20)

host_c_test(NAME winmm.device_arrival SOURCE t_device_arrival.c COMPONENT winmm TIMEOUT 20)
