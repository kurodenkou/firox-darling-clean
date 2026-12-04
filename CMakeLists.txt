cmake_minimum_required(VERSION 3.16)
project(boxarm LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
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

# --- boxarm ------------------------------------------------------------------
add_executable(boxarm
    src/main.cpp
    src/log.cpp
    src/macho/loader.cpp
    src/cpu/cpu.cpp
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
target_link_libraries(boxarm PRIVATE dynarmic m ZLIB::ZLIB)

# --- tests -------------------------------------------------------------------
include(CTest)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
