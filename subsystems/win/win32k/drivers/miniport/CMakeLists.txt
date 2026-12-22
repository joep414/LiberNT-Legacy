
add_subdirectory(uefifb)
if(ARCH STREQUAL "i386")
    add_subdirectory(vbe)
    add_subdirectory(vga)
endif()
add_registry_inf(uefifb/uefifb_demand_reg.inf)
