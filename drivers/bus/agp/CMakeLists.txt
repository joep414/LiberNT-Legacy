list(APPEND SOURCE
    agp.c
    amd.c
    chipset.c
    config.c
    gart.c
    generic3.c
    intel.c
    rate.c
    sis.c
    via.c)

add_library(agp MODULE ${SOURCE} agp.rc)
set_module_type(agp kernelmodedriver)
add_importlibs(agp ntoskrnl hal)
add_cd_file(TARGET agp DESTINATION libernt/system32/drivers FOR all)
