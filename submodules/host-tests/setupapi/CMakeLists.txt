# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Device installation library tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME setupapi.install_interfaces SOURCE t_install_interfaces.c
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/setupapi ${LIBERNT_BINARY_DIR}/dll/win32/setupapi
    DEFINES UNICODE _UNICODE _SETUPAPI_ _CFGMGR32_ WIN32_NO_STATUS WINVER=0xA00 _WIN32_WINNT=0xA00 _WIN32_IE=0xA00 _SETUPAPI_VER=0xA00)

host_c_test(NAME setupapi.list_interfaces SOURCE t_list_interfaces.c
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/setupapi ${LIBERNT_BINARY_DIR}/dll/win32/setupapi
    DEFINES UNICODE _UNICODE _SETUPAPI_ _CFGMGR32_ WIN32_NO_STATUS WINVER=0xA00 _WIN32_WINNT=0xA00 _WIN32_IE=0xA00 _SETUPAPI_VER=0xA00)

host_c_test(NAME setupapi.property_keys SOURCE t_property_keys.c
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/setupapi ${LIBERNT_BINARY_DIR}/dll/win32/setupapi
    DEFINES UNICODE _UNICODE _SETUPAPI_ _CFGMGR32_ WIN32_NO_STATUS WINVER=0xA00 _WIN32_WINNT=0xA00 _WIN32_IE=0xA00 _SETUPAPI_VER=0xA00)

# Built without COMPONENT: the Wine headers setupapi puts first in its include path clash with the host's NDK
host_c_test(NAME setupapi.inf_reads SOURCE t_inf_reads.c
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/setupapi ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/libernt/idl
    DEFINES _SETUPAPI_ _CFGMGR32_ WIN32_NO_STATUS UNICODE _UNICODE WINVER=0xA00 _WIN32_WINNT=0xA00 _WIN32_IE=0x0A00
            _SETUPAPI_VER=0xA00)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/find_driver.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/newdev/wizard.c
    FUNCTIONS FindDriverProc)
host_c_test(NAME setupapi.driver_search_thread SOURCE t_driver_search_thread.c
    SOURCES ${CMAKE_CURRENT_BINARY_DIR}/find_driver.h INCLUDES ${CMAKE_CURRENT_BINARY_DIR} DEFINES UNICODE _UNICODE)
