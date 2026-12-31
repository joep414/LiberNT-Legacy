
# A 16-bit module is a 32-bit PE file that carries its NE module, as in Wine.
# add_win16_module(<file name> [DLL_NAME name] [MAIN_MODULE dll] [HEAP size]
#                  [PROGRAM] SOURCES ... [RESOURCES rc] [IMPORTS ...] [IMPORTS16 ...] [LIBS ...])
function(add_win16_module _file)
    cmake_parse_arguments(_w16 "PROGRAM" "DLL_NAME;MAIN_MODULE;HEAP;RESOURCES" "SOURCES;IMPORTS;IMPORTS16;LIBS" ${ARGN})

    get_filename_component(_name ${_file} NAME_WE)
    get_filename_component(_suffix ${_file} LAST_EXT)
    set(_target ${_name}16)
    set(_spec ${CMAKE_CURRENT_SOURCE_DIR}/${_file}.spec)
    set(_glue ${CMAKE_CURRENT_BINARY_DIR}/${_name}_glue.S)
    set(_def ${CMAKE_CURRENT_BINARY_DIR}/${_name}_implib.def)
    set(_implib ${CMAKE_CURRENT_BINARY_DIR}/lib${_target}.a)

    # A program has the entry point WinMain16, and exports nothing
    if(_w16_PROGRAM)
        set(_mode --exe)
        set(_spec_args)
        set(_spec)
    else()
        set(_mode --dll)
        set(_spec_args -E ${_spec})
    endif()

    set(_args -b i686-w64-mingw32 -m16 -F ${_file})
    if(_w16_DLL_NAME)
        list(APPEND _args -N ${_w16_DLL_NAME})
    endif()
    if(_w16_MAIN_MODULE)
        list(APPEND _args -M ${_w16_MAIN_MODULE})
    endif()
    if(_w16_HEAP)
        list(APPEND _args -H ${_w16_HEAP})
    endif()

    set(_res)
    set(_glue_deps ${_spec} native-winebuild)
    if(_w16_RESOURCES)
        set(_res ${CMAKE_CURRENT_BINARY_DIR}/${_name}.res)
        add_custom_command(
            OUTPUT ${_res}
            COMMAND ${CMAKE_RC_COMPILER} -O res -DRC_INVOKED -I${CMAKE_CURRENT_SOURCE_DIR}
                    -I${LIBERNT_SOURCE_DIR}/dll/win16/include -I${LIBERNT_SOURCE_DIR}/sdk/include/wine
                    -I${LIBERNT_SOURCE_DIR}/sdk/include -I${LIBERNT_SOURCE_DIR}/sdk/include/psdk
                    ${CMAKE_CURRENT_SOURCE_DIR}/${_w16_RESOURCES} ${_res}
            DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/${_w16_RESOURCES})
        list(APPEND _glue_deps ${_res})
        set(_res -r ${_res})
    endif()

    add_custom_command(
        OUTPUT ${_glue}
        COMMAND native-winebuild ${_mode} ${_args} -o ${_glue} ${_spec_args} ${_res}
        DEPENDS ${_glue_deps})

    if(NOT _w16_PROGRAM)
        add_custom_command(
            OUTPUT ${_def}
            COMMAND native-winebuild --def ${_args} -o ${_def} -E ${_spec}
            DEPENDS ${_spec} native-winebuild)
        add_custom_command(
            OUTPUT ${_implib}
            COMMAND ${CMAKE_COMMAND} -E rm -f ${_implib}
            COMMAND ${CMAKE_DLLTOOL} -d ${_def} -k -l ${_implib} -m ${LLVM_DLLTOOL_MACHINE} -t ${_target}
            DEPENDS ${_def}
            WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
        add_custom_target(lib${_target}_implib DEPENDS ${_implib})
        _add_library(lib${_target} STATIC IMPORTED GLOBAL)
        set_target_properties(lib${_target} PROPERTIES IMPORTED_LOCATION ${_implib})
        add_dependencies(lib${_target} lib${_target}_implib)
    endif()

    add_library(${_target} MODULE ${_w16_SOURCES} ${_glue})
    set_module_type(${_target} win32dll)
    set_target_properties(${_target} PROPERTIES OUTPUT_NAME ${_name} SUFFIX ${_suffix})
    target_include_directories(${_target} BEFORE PRIVATE
        ${LIBERNT_SOURCE_DIR}/dll/win16/include
        ${LIBERNT_SOURCE_DIR}/sdk/include/wine
        ${LIBERNT_BINARY_DIR}/sdk/include/wine)
    target_compile_definitions(${_target} PRIVATE __WINESRC__)
    target_link_libraries(${_target} win16crt ${_w16_LIBS} wine ${PSEH_LIB} oldnames)
    foreach(_lib ${_w16_IMPORTS16})
        target_link_libraries(${_target} lib${_lib}16)
    endforeach()
    add_importlibs(${_target} ${_w16_IMPORTS} msvcrt kernel32 ntdll)
    add_dependencies(${_target} psdk)
    add_cd_file(TARGET ${_target} DESTINATION libernt/system32 FOR all)
endfunction()
