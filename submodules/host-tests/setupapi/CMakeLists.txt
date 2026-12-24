# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Setup API host tests
# COPYRIGHT:   Copyright 2026 LiberNT

# Built without COMPONENT: the Wine headers setupapi puts first in its include path clash with the host's NDK
host_c_test(NAME setupapi.inf_reads SOURCE t_inf_reads.c
    INCLUDES ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/setupapi ${REACTOS_HOST_SOURCE_ROOT}/sdk/include/libernt/idl
    DEFINES _SETUPAPI_ _CFGMGR32_ WIN32_NO_STATUS UNICODE _UNICODE WINVER=0xA00 _WIN32_WINNT=0xA00 _WIN32_IE=0x0A00
            _SETUPAPI_VER=0xA00)
