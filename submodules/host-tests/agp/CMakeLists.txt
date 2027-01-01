foreach(Test aperture rate chipset driver)
    host_c_test(NAME agp.${Test} SOURCE t_${Test}.c INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/drivers/bus/agp ${CMAKE_CURRENT_SOURCE_DIR})
endforeach()
