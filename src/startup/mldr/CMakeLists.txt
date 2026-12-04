project(mldr)

cmake_minimum_required(VERSION 3.13)

option(MLDR_ARM64 "Build the arm64 emulation path for mldr using Dynarmic" ON)

if(MLDR_ARM64)
    set(BOXARM_SOURCE_DIR "${CMAKE_SOURCE_DIR}/src/external/boxarm" CACHE PATH "BoxArm source checkout")
    if(NOT TARGET boxarm-cpu)
        if(NOT EXISTS "${BOXARM_SOURCE_DIR}/CMakeLists.txt")
            message(FATAL_ERROR "BoxArm submodule missing. Run git submodule update --init --recursive.")
        endif()
        function(add_mldr_boxarm)
            # Darling also builds the BSD fmt executable.
            find_package(fmt 9 CONFIG REQUIRED)
            get_directory_property(mldr_includes INCLUDE_DIRECTORIES)
            set_property(DIRECTORY PROPERTY INCLUDE_DIRECTORIES "")
            set(CMAKE_NO_SYSTEM_FROM_IMPORTED ON)
            if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
                # Prevent Dynarmic's defaults from changing Darling's build type.
                set(CMAKE_BUILD_TYPE Release)
            endif()
            add_subdirectory("${BOXARM_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/boxarm" EXCLUDE_FROM_ALL)
            set_property(DIRECTORY PROPERTY INCLUDE_DIRECTORIES "${mldr_includes}")
        endfunction()
        add_mldr_boxarm()
    endif()
endif()

set_source_files_properties(${CMAKE_BINARY_DIR}/src/external/darlingserver/src/rpc.c PROPERTIES
    GENERATED TRUE
)

add_library(mldr_dserver_rpc STATIC ${CMAKE_BINARY_DIR}/src/external/darlingserver/src/rpc.c)
add_dependencies(mldr_dserver_rpc generate_dserver_rpc_wrappers)
target_compile_options(mldr_dserver_rpc PRIVATE -include ${CMAKE_CURRENT_SOURCE_DIR}/resources/dserver-rpc-defs.h)
add_dependencies(mldr_dserver_rpc rtsig_h)
target_include_directories(mldr_dserver_rpc PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/..)

set(mldr_sources
    mldr.c
    commpage.c
    elfcalls/elfcalls.c
    elfcalls/threads.c
)
# mldr32 runs 32-bit x86 binaries only, so it never gets the ARM64 JIT.
set(mldr32_sources ${mldr_sources})

set(mldr_include_dirs
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_BINARY_DIR}/src/include
    ${CMAKE_SOURCE_DIR}/src/include
    ${CMAKE_SOURCE_DIR}/src/startup
    ${CMAKE_BINARY_DIR}/src/external/darlingserver/include
    ${CMAKE_SOURCE_DIR}/src/external/darlingserver/include
)
set(mldr_definitions
    DARLING DARWIN PLATFORM_MacOSX TARGET_OS_MAC=1
    _DARWIN_C_SOURCE _GNU_SOURCE __APPLE__ __DYNAMIC__ __MACH__
    INSTALL_PREFIX="${CMAKE_INSTALL_PREFIX}"
)

if(MLDR_ARM64)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(thunk_generator "${BOXARM_SOURCE_DIR}/tools/gen-thunks.py")
    set(thunk_sdk "${BOXARM_SOURCE_DIR}/tests/sdk/include")
    file(GLOB_RECURSE thunk_sdk_headers CONFIGURE_DEPENDS "${thunk_sdk}/*.h")

    function(generate_mldr_leaf_stubs group immediate table_name)
        string(TOUPPER "${group}" group_upper)
        set(stubs "${CMAKE_CURRENT_BINARY_DIR}/arm64-${group}-stubs.S")
        set(table "${CMAKE_CURRENT_BINARY_DIR}/arm64-${group}-thunks.c")
        set(manifest "${CMAKE_CURRENT_SOURCE_DIR}/arm64-${group}.thunks")
        add_custom_command(
            OUTPUT "${table}" "${stubs}"
            COMMAND "${Python3_EXECUTABLE}" "${thunk_generator}" --clang "${CMAKE_C_COMPILER}"
                --svc-stubs "${stubs}" --svc-number "${immediate}" --table-name "${table_name}"
                "${manifest}" "${thunk_sdk}" "${table}"
            DEPENDS "${thunk_generator}" "${manifest}" ${thunk_sdk_headers}
            VERBATIM)
        add_custom_target(mldr_${group}_stubs DEPENDS "${table}" "${stubs}")
        set_source_files_properties("${table}" PROPERTIES COMPILE_OPTIONS -fno-builtin)
        set(MLDR_${group_upper}_STUBS "${stubs}" CACHE INTERNAL "Generated ARM64 ${group} stubs")
        set(mldr_sources ${mldr_sources} "${table}" PARENT_SCOPE)
    endfunction()

    generate_mldr_leaf_stubs(libm 0x8b boxarm_generic_thunks)
    generate_mldr_leaf_stubs(memory 0x8c darling_memory_thunks)
    set(arm64_runtime_sources
        arm64-jit.cpp
        arm64-jit-kqueue.cpp
        arm64-jit-libm.cpp
        arm64-jit-mach.cpp
        arm64-jit-signals.cpp
        arm64-jit-spawn.cpp
        arm64-jit-syscalls.cpp
        arm64-jit-threads.cpp
        arm64-jit-x11.cpp)
    list(APPEND mldr_sources ${arm64_runtime_sources})
    if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
        # Memory callbacks run for every emulated load and store.
        set_property(SOURCE ${arm64_runtime_sources} APPEND PROPERTY COMPILE_OPTIONS -O2)
    endif()
endif()

add_executable(mldr ${mldr_sources})
target_include_directories(mldr PRIVATE ${mldr_include_dirs})
target_compile_options(mldr PRIVATE -pthread)
target_link_options(mldr PRIVATE -pthread)
target_compile_definitions(mldr PRIVATE ${mldr_definitions})
target_link_libraries(mldr PRIVATE -lrt -ldl mldr_dserver_rpc -lm)

if(MLDR_ARM64)
    target_link_libraries(mldr PRIVATE boxarm-cpu pthread)
    target_compile_definitions(mldr PRIVATE MLDR_ARM64)
    target_compile_definitions(mldr_dserver_rpc PRIVATE MLDR_ARM64)
    if(COMPONENT_gui)
        find_package(X11 REQUIRED)
        find_package(Freetype REQUIRED)
        find_package(Fontconfig REQUIRED)
        find_package(TIFF REQUIRED)
        target_include_directories(mldr PRIVATE ${TIFF_INCLUDE_DIRS})
        target_include_directories(mldr PRIVATE ${FREETYPE_INCLUDE_DIRS} ${Fontconfig_INCLUDE_DIRS})
        target_include_directories(mldr PRIVATE ${X11_INCLUDE_DIR})
        target_compile_definitions(mldr PRIVATE MLDR_ARM64_X11)
    endif()
    set_property(TARGET mldr PROPERTY CXX_STANDARD 17)
endif()

install(TARGETS mldr DESTINATION libexec/darling/usr/libexec/darling)

configure_file(darling.conf.in darling.conf @ONLY)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/darling.conf" DESTINATION lib/binfmt.d)

if (BUILD_TARGET_32BIT)
    add_library(mldr32_dserver_rpc STATIC ${CMAKE_BINARY_DIR}/src/external/darlingserver/src/rpc.c)
    add_dependencies(mldr32_dserver_rpc generate_dserver_rpc_wrappers)
    target_compile_options(mldr32_dserver_rpc PRIVATE -include ${CMAKE_CURRENT_SOURCE_DIR}/resources/dserver-rpc-defs.h)
    target_compile_options(mldr32_dserver_rpc PRIVATE -m32)
    target_link_options(mldr32_dserver_rpc PRIVATE -m32)
    add_dependencies(mldr32_dserver_rpc rtsig_h)
    target_include_directories(mldr32_dserver_rpc PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/..)

    add_executable(mldr32 ${mldr32_sources})
    target_include_directories(mldr32 PRIVATE ${mldr_include_dirs})
    target_compile_definitions(mldr32 PRIVATE ${mldr_definitions})
    target_compile_options(mldr32 PRIVATE -m32)
    target_link_options(mldr32 PRIVATE -m32)
    target_compile_options(mldr32 PRIVATE -pthread)
    target_link_options(mldr32 PRIVATE -pthread)
    target_link_libraries(mldr32 PRIVATE -lrt -ldl mldr32_dserver_rpc -lm)

    install(TARGETS mldr32 DESTINATION libexec/darling/usr/libexec/darling)
endif()
