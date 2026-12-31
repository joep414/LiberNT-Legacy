
add_host_tool(winebuild
    import.c
    main.c
    parser.c
    relay.c
    res16.c
    res32.c
    spec16.c
    spec32.c
    utils.c)
target_include_directories(winebuild BEFORE PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(winebuild PRIVATE host_includes)
