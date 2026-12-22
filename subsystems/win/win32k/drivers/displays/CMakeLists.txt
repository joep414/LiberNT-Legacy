
add_subdirectory(cdd)
add_subdirectory(discdd)
add_subdirectory(framebuf)
if(ARCH STREQUAL "i386")
    add_subdirectory(vga)
endif()
