# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Stall end tick arithmetic and CMOS RTC host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT contributors

host_c_test(NAME haltime.stall SOURCE test.c COMPONENT lib_hal_generic)
host_c_test(NAME haltime.cmos SOURCE t_cmos.c COMPONENT lib_hal_generic)
host_c_test(NAME haltime.wake_alarm SOURCE t_wake_alarm.c COMPONENT lib_hal_acpi)

set(HAL_SLEEP ${LIBERNT_HOST_SOURCE_ROOT}/hal/halx86/acpi/sleep.c)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/memory_types.h SOURCE ${HAL_SLEEP}
    BLOCKS "#define MSR_TIME_STAMP_COUNTER" "};" "typedef struct _HALP_SLEEP_PROCESSOR" "} HALP_SLEEP_PROCESSOR, *PHALP_SLEEP_PROCESSOR;"
    FUNCTIONS HalpSleepMtrrsMatch HalpSleepRestoreMemoryTypes HalpSleepRestoreProcessor)
host_c_test(NAME haltime.memory_types SOURCE memory_types_test.c COMPONENT lib_hal_acpi
    SOURCES ${CMAKE_CURRENT_BINARY_DIR}/memory_types.h
    INCLUDES ${CMAKE_CURRENT_BINARY_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/../ke)
