# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Tests of the CDFS driver
# COPYRIGHT:   Copyright 2026 LiberNT

# The compiler sees a handler entered only from the start of its guarded block, so clang at -O2 gives it the value a
# local had there, as in the i386 driver. GCC never does around a sigsetjmp, and would hide the loss.
find_program(HOST_TEST_CLANG NAMES clang)

function(cdfs_raise_test NAME SOURCE)
    if(NOT HOST_TEST_CLANG)
        message(STATUS "cdfs: ${NAME}: no clang, not built")
        return()
    endif()
    # The host's intrin.h has its own __readeflags
    host_c_test(NAME ${NAME} SOURCE ${SOURCE} COMPONENT cdfs OPTIONS -O2 -w DEFINES __IA32INTRIN_H)
    string(REPLACE "." "_" Target ${NAME})
    if(TARGET ${Target})
        set_target_properties(${Target} PROPERTIES
            C_COMPILER_LAUNCHER "sh;${CMAKE_CURRENT_SOURCE_DIR}/clang.sh;${HOST_TEST_CLANG}")
    endif()
endfunction()

cdfs_raise_test(cdfs.dispatch_raise t_dispatch_raise.c)
cdfs_raise_test(cdfs.query_raise t_query_raise.c)
host_c_test(NAME cdfs.verify_flag SOURCE t_verify_flag.c COMPONENT cdfs)
