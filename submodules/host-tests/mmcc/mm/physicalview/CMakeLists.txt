# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Physical memory view caching regression
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME mm.physical_view SOURCE t_physical_view.c COMPONENT ntoskrnl)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/protection_from_win32.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/mm/nt/ntprotect.c
    FUNCTIONS MiProtectionFromWin32)
host_c_test(NAME mm.io_space_write_combine SOURCE t_io_space_write_combine.c COMPONENT ntoskrnl
    SOURCES ${CMAKE_CURRENT_BINARY_DIR}/protection_from_win32.h INCLUDES ${CMAKE_CURRENT_BINARY_DIR})
