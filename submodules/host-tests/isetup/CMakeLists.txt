# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     The archive reader of the setup launcher (base/setup/isetup/archive.c), under ASan and UBSan
# COPYRIGHT:   Copyright 2026 LiberNT

add_executable(isetup_archive t_archive.c ${LIBERNT_HOST_SOURCE_ROOT}/base/setup/isetup/archive.c)
target_include_directories(isetup_archive PRIVATE ${LIBERNT_HOST_SOURCE_ROOT}/base/setup/isetup)
target_compile_options(isetup_archive PRIVATE -std=gnu11 -Wall -Wextra -Werror -g -O1 -fsanitize=address,undefined
    -fno-sanitize-recover=undefined -fno-omit-frame-pointer)
target_link_options(isetup_archive PRIVATE -fsanitize=address,undefined)
add_test(NAME isetup.archive COMMAND isetup_archive)
set_tests_properties(isetup.archive PROPERTIES TIMEOUT 20)
