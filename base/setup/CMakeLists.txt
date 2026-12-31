
if(WOW64_I386_RUNTIME OR ENABLE_WOW64)
    add_subdirectory(isetup)
endif()
add_subdirectory(lib)
add_subdirectory(libernt)
add_subdirectory(setup)
