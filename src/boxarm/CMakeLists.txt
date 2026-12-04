cmake_minimum_required(VERSION 3.16)
project(boxarm LANGUAGES C CXX)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(BOXARM_STANDALONE_DEFAULT ON)
else()
    set(BOXARM_STANDALONE_DEFAULT OFF)
endif()
option(BOXARM_BUILD_STANDALONE "Build the standalone boxarm executable" ${BOXARM_STANDALONE_DEFAULT})

if(BOXARM_BUILD_STANDALONE AND NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "" FORCE)
endif()

if(NOT CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64|amd64")
    message(WARNING "boxARM targets x86_64 hosts; ${CMAKE_SYSTEM_PROCESSOR} is untested")
endif()

# --- Dynarmic (A64 JIT) ------------------------------------------------------
if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/externals/dynarmic/CMakeLists.txt")
    message(FATAL_ERROR "Dynarmic submodule missing: run `git submodule update --init`")
endif()
set(DYNARMIC_TESTS OFF CACHE BOOL "" FORCE)
set(DYNARMIC_USE_BUNDLED_EXTERNALS ON CACHE BOOL "" FORCE)
set(DYNARMIC_FRONTENDS "A64" CACHE STRING "" FORCE)
set(DYNARMIC_WARNINGS_AS_ERRORS OFF CACHE BOOL "" FORCE)
set(DYNARMIC_USE_PRECOMPILED_HEADERS OFF CACHE BOOL "" FORCE)
# CMake 4 refuses cmake_minimum_required(VERSION < 3.5), which Dynarmic's
# bundled robin-map still declares. Let the submodules configure with 3.5
# policies unless the user picked a floor themselves.
if(NOT DEFINED CMAKE_POLICY_VERSION_MINIMUM)
    set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
endif()
add_subdirectory(externals/dynarmic EXCLUDE_FROM_ALL)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    # Clang does not match this version of mcl's dependent template
    # specialization against libstdc++'s std::integer_sequence.
    target_include_directories(dynarmic BEFORE PRIVATE externals/compat)
endif()

add_library(boxarm-cpu STATIC
    src/cpu/boxarm-cpu.cpp
    src/cpu/cpu.cpp
    src/cpu/native-call.cpp
    src/log.cpp
)
target_include_directories(boxarm-cpu PUBLIC src)
target_compile_features(boxarm-cpu PUBLIC cxx_std_20)
target_compile_options(boxarm-cpu PRIVATE -Wall -Wextra -mcx16)
target_link_libraries(boxarm-cpu PRIVATE dynarmic)

if(NOT BOXARM_BUILD_STANDALONE)
    return()
endif()

# --- boxarm ------------------------------------------------------------------
add_executable(boxarm
    src/main.cpp
    src/macho/loader.cpp
    src/darwin/abi.cpp
    src/darwin/process.cpp
    src/darwin/syscalls.cpp
    src/darwin/stdio.cpp
    src/thunks/thunks.cpp
    src/thunks/libsystem.cpp
    src/thunks/libsystem_posix.cpp
    src/thunks/exec.cpp
    src/thunks/signals.cpp
    src/thunks/threads.cpp
    src/thunks/zlib.cpp
    src/thunks/blocks.cpp
    src/thunks/objc.cpp
    src/thunks/dispatch.cpp
    src/thunks/libsystem_generated.c
)
target_include_directories(boxarm PRIVATE src)
target_compile_options(boxarm PRIVATE -Wall -Wextra -mcx16)
# The generic thunk table takes the address of libc/libm functions; keep the
# compiler from turning those into builtins.
set_source_files_properties(src/thunks/libsystem_generated.c PROPERTIES COMPILE_OPTIONS "-fno-builtin")
find_package(ZLIB REQUIRED)
target_link_libraries(boxarm PRIVATE boxarm-cpu m ZLIB::ZLIB)

# --- tests -------------------------------------------------------------------
include(CTest)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
