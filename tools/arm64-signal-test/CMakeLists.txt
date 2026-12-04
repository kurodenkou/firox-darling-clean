# Tests the ARM64 loader's guest signal delivery (src/startup/mldr/
# arm64-jit-signals.cpp) against the pinned BoxArm CPU, without building or
# running Darling:
#
#   cmake -S tools/arm64-signal-test -B build-signal-test
#   cmake --build build-signal-test
#   ctest --test-dir build-signal-test --output-on-failure
#
# Needs clang, ld.lld and llvm-objcopy for the arm64 guest.
cmake_minimum_required(VERSION 3.16)
project(arm64_signal_test C CXX)

set(DARLING_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../..")
set(BOXARM_SOURCE_DIR "${DARLING_ROOT}/src/external/boxarm" CACHE PATH "BoxArm source checkout")
if(NOT EXISTS "${BOXARM_SOURCE_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "BoxArm not found: run `git submodule update --init src/external/boxarm` or set BOXARM_SOURCE_DIR")
endif()
add_subdirectory("${BOXARM_SOURCE_DIR}" boxarm EXCLUDE_FROM_ALL)

find_program(GUEST_CLANG NAMES clang clang-18 REQUIRED)
find_program(GUEST_LLD NAMES ld.lld ld.lld-18 REQUIRED)
find_program(GUEST_OBJCOPY NAMES llvm-objcopy llvm-objcopy-18 REQUIRED)

set(guest "${CMAKE_CURRENT_BINARY_DIR}/guest.bin")
add_custom_command(
    OUTPUT "${guest}"
    COMMAND "${GUEST_CLANG}" -target aarch64-linux-gnu -march=armv8.4-a -O2 -ffreestanding
            -fno-stack-protector -fPIC -fvisibility=hidden -fno-asynchronous-unwind-tables -fno-builtin
            -c "${CMAKE_CURRENT_SOURCE_DIR}/guest.c" -o guest.o
    COMMAND "${GUEST_LLD}" -T "${CMAKE_CURRENT_SOURCE_DIR}/link.ld" -static --no-dynamic-linker guest.o -o guest.elf
    COMMAND "${GUEST_OBJCOPY}" -O binary guest.elf "${guest}"
    DEPENDS guest.c link.ld
    VERBATIM)
add_custom_target(arm64_signal_guest ALL DEPENDS "${guest}")

set(mldr "${DARLING_ROOT}/src/startup/mldr")
add_executable(arm64-signal-test driver.cpp "${mldr}/arm64-jit-signals.cpp")
target_include_directories(arm64-signal-test PRIVATE "${mldr}")
target_compile_features(arm64-signal-test PRIVATE cxx_std_20)
target_compile_options(arm64-signal-test PRIVATE -Wall -Wextra)
target_link_libraries(arm64-signal-test PRIVATE boxarm-cpu dynarmic pthread)
add_dependencies(arm64-signal-test arm64_signal_guest)

enable_testing()
add_test(NAME arm64_signals COMMAND arm64-signal-test "${guest}")
set_tests_properties(arm64_signals PROPERTIES TIMEOUT 60)
