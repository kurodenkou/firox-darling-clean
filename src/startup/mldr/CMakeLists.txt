project(mldr)

cmake_minimum_required(VERSION 3.13)

option(MLDR_ARM64 "Build the arm64 emulation path for mldr using Dynarmic" ON)

if(MLDR_ARM64)
    set(MLDR_DYNARMIC_ROOT "/usr/local" CACHE PATH "Prefix containing the Dynarmic headers and static libraries")
    message(STATUS "MLDR_ARM64: using pre-installed Dynarmic at ${MLDR_DYNARMIC_ROOT}")
    find_package(Boost 1.57 REQUIRED)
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
    list(APPEND mldr_sources arm64-jit.cpp)
    if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
        # Memory callbacks run for every emulated load and store.
        set_property(SOURCE arm64-jit.cpp APPEND PROPERTY COMPILE_OPTIONS -O2)
    endif()
endif()

add_executable(mldr ${mldr_sources})
target_include_directories(mldr PRIVATE ${mldr_include_dirs})
target_compile_options(mldr PRIVATE -pthread)
target_link_options(mldr PRIVATE -pthread)
target_compile_definitions(mldr PRIVATE ${mldr_definitions})
target_link_libraries(mldr PRIVATE -lrt -ldl mldr_dserver_rpc -lm)

if(MLDR_ARM64)
    target_include_directories(mldr PRIVATE ${MLDR_DYNARMIC_ROOT}/include ${Boost_INCLUDE_DIRS})
    target_link_libraries(mldr PRIVATE
        ${MLDR_DYNARMIC_ROOT}/lib64/libdynarmic.a
        ${MLDR_DYNARMIC_ROOT}/lib64/libZydis.a
        ${MLDR_DYNARMIC_ROOT}/lib64/libfmt.a
        ${MLDR_DYNARMIC_ROOT}/lib64/libmcl.a
        c++ pthread)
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
