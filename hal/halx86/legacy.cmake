
# Buses, resources and device enumeration without ACPI

list(APPEND HAL_LEGACY_SOURCE
    legacy/bus/bushndlr.c
    legacy/bus/cmosbus.c
    legacy/bus/isabus.c
    legacy/bus/sysbus.c
    legacy/bussupp.c
    legacy/halpcat.c
    legacy/halpnpdd.c)

add_library(lib_hal_legacy OBJECT ${HAL_LEGACY_SOURCE})
add_dependencies(lib_hal_legacy bugcodes xdk)
target_compile_definitions(lib_hal_legacy PRIVATE CONFIG_SMP HALP_LEGACY_LAYER)
