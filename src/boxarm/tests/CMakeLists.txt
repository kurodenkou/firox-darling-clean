# libboxarm-cpu on its own, from C, with hand-assembled guest code.
add_executable(cpu_capi host/cpu_capi.c)
target_compile_options(cpu_capi PRIVATE -Wall -Wextra)
set_target_properties(cpu_capi PROPERTIES C_STANDARD 11 LINKER_LANGUAGE CXX)
target_compile_definitions(cpu_capi PRIVATE _POSIX_C_SOURCE=200809L)
target_link_libraries(cpu_capi PRIVATE boxarm-cpu dynarmic pthread)
add_test(NAME cpu_capi COMMAND cpu_capi)
set_tests_properties(cpu_capi PROPERTIES TIMEOUT 30 PASS_REGULAR_EXPRESSION "checks, 0 failed")

# Guest test programs are arm64 Mach-O executables built on the Linux host
# with clang (-target arm64-apple-macos11) and lld's Mach-O linker.

find_program(GUEST_CLANG NAMES clang clang-18)
find_program(GUEST_LLD NAMES ld64.lld ld64.lld-18 lld lld-18)
find_program(LIPO NAMES llvm-lipo llvm-lipo-18)

if(NOT GUEST_CLANG OR NOT GUEST_LLD)
    message(WARNING "clang + lld not found: guest tests disabled")
    return()
endif()

get_filename_component(_lld_name "${GUEST_LLD}" NAME)
if(_lld_name MATCHES "^ld64")
    set(GUEST_LINK "${GUEST_LLD}")
else()
    set(GUEST_LINK "${GUEST_LLD}" -flavor darwin)
endif()

set(GUEST_TARGET -target arm64-apple-macos11)
set(GUEST_DIR ${CMAKE_CURRENT_BINARY_DIR}/guest)
file(MAKE_DIRECTORY ${GUEST_DIR})

# add_guest(<name> <source> [extra linker flags...])
function(add_guest name src)
    set(obj ${GUEST_DIR}/${name}.o)
    set(exe ${GUEST_DIR}/${name})
    set(cflags ${GUEST_TARGET} -O2 -ffreestanding -fno-builtin -fno-stack-protector -fno-stack-check)
    set(ldflags -arch arm64 -platform_version macos 11.0 11.0 -e _main ${ARGN})
    add_custom_command(
        OUTPUT ${exe}
        COMMAND ${GUEST_CLANG} ${cflags} -c ${CMAKE_CURRENT_SOURCE_DIR}/${src} -o ${obj}
        COMMAND ${GUEST_LINK} ${ldflags} ${obj} -o ${exe}
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/${src} ${CMAKE_CURRENT_SOURCE_DIR}/guest/darwin.h
        COMMENT "Building arm64 Mach-O ${name}"
        VERBATIM)
    add_custom_target(guest_${name} ALL DEPENDS ${exe})
    set(GUEST_${name} ${exe} PARENT_SCOPE)
endfunction()

add_guest(hello guest/hello.S)
add_guest(cmain guest/cmain.c -fixup_chains)      # LC_DYLD_CHAINED_FIXUPS rebases
add_guest(cmain_opcodes guest/cmain.c)            # classic LC_DYLD_INFO_ONLY rebases
add_guest(syscalls guest/syscalls.c)
add_guest(imports guest/imports.c -undefined dynamic_lookup)
add_guest(imports_chained guest/imports.c -undefined dynamic_lookup -fixup_chains)

# --- Milestone 2: programs built against the mini SDK and libSystem.tbd ------
# libSystem.tbd is generated from the thunk table, so test programs link
# exactly like macOS programs: LC_LOAD_DYLIB /usr/lib/libSystem.B.dylib and
# two-level-namespace binds.
execute_process(COMMAND ${GUEST_CLANG} -print-resource-dir OUTPUT_VARIABLE CLANG_RESOURCE_DIR
                OUTPUT_STRIP_TRAILING_WHITESPACE)
set(LIBSYSTEM_TBD ${GUEST_DIR}/libSystem.tbd)
add_custom_command(
    OUTPUT ${LIBSYSTEM_TBD}
    COMMAND $<TARGET_FILE:boxarm> --print-libsystem-tbd > ${LIBSYSTEM_TBD}
    DEPENDS boxarm
    COMMENT "Generating libSystem.tbd from the thunk table"
    VERBATIM)
add_custom_target(libsystem_tbd ALL DEPENDS ${LIBSYSTEM_TBD})
set(LIBOBJC_TBD ${GUEST_DIR}/libobjc.tbd)
set(COREFOUNDATION_TBD ${CMAKE_CURRENT_SOURCE_DIR}/sdk/CoreFoundation.tbd)
set(FOUNDATION_TBD ${CMAKE_CURRENT_SOURCE_DIR}/sdk/Foundation.tbd)
add_custom_command(
    OUTPUT ${LIBOBJC_TBD}
    COMMAND $<TARGET_FILE:boxarm> --print-libobjc-tbd > ${LIBOBJC_TBD}
    DEPENDS boxarm
    COMMENT "Generating libobjc.tbd from the Objective-C runtime's exports"
    VERBATIM)
add_custom_target(libobjc_tbd ALL DEPENDS ${LIBOBJC_TBD})

set(SDK_DIR ${CMAKE_CURRENT_SOURCE_DIR}/sdk/include)
file(GLOB_RECURSE SDK_HEADERS ${SDK_DIR}/*.h)

# add_sdk_guest(<name> <source> [OBJC] [CFLAGS flags...] [LDFLAGS flags...])
# OBJC links libobjc.tbd as well.
function(add_sdk_guest name src)
    cmake_parse_arguments(ARG "OBJC" "" "CFLAGS;LDFLAGS" ${ARGN})
    set(obj ${GUEST_DIR}/${name}.o)
    set(exe ${GUEST_DIR}/${name})
    set(cflags ${GUEST_TARGET} -nostdinc -isystem ${CLANG_RESOURCE_DIR}/include -isystem ${SDK_DIR}
               -O2 -D_FORTIFY_SOURCE=2 -fstack-protector-strong -Wall ${ARG_CFLAGS})
    set(libs ${LIBSYSTEM_TBD})
    if(ARG_OBJC)
        list(APPEND libs ${LIBOBJC_TBD} ${COREFOUNDATION_TBD})
        # Foundation installs NSString's Objective-C bridges during initialization.
        list(APPEND ARG_LDFLAGS -needed_library ${FOUNDATION_TBD})
        set(foundation_dependency ${FOUNDATION_TBD})
    endif()
    add_custom_command(
        OUTPUT ${exe}
        COMMAND ${GUEST_CLANG} ${cflags} -c ${CMAKE_CURRENT_SOURCE_DIR}/${src} -o ${obj}
        COMMAND ${GUEST_LINK} -arch arm64 -platform_version macos 11.0 11.0 ${ARG_LDFLAGS} ${obj}
                ${libs} -o ${exe}
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/${src} ${SDK_HEADERS} ${libs} ${foundation_dependency}
        COMMENT "Building arm64 Mach-O ${name} (mini SDK)"
        VERBATIM)
    add_custom_target(guest_${name} ALL DEPENDS ${exe})
    set(GUEST_${name} ${exe} PARENT_SCOPE)
endfunction()

add_sdk_guest(hello_libc guest/hello_libc.c)
add_sdk_guest(libc_suite guest/libc_suite.c LDFLAGS -fixup_chains)
add_sdk_guest(libc_suite_opcodes guest/libc_suite.c)
add_sdk_guest(wc guest/wc.c)
add_sdk_guest(missing guest/missing.c LDFLAGS -undefined dynamic_lookup)
add_sdk_guest(posix_suite guest/posix_suite.c LDFLAGS -fixup_chains)
add_sdk_guest(signals guest/signals.c)
add_sdk_guest(threads guest/threads.c)
add_sdk_guest(dispatch guest/dispatch.c)
# Milestone 4: Objective-C.
add_sdk_guest(objc_runtime guest/objc_runtime.m OBJC LDFLAGS -fixup_chains)
add_sdk_guest(objc_arc guest/objc_arc.m OBJC CFLAGS -fobjc-arc)

# An arm64 dylib found through @rpath, slid, rebased and initialized; built
# with chained fixups and with classic opcodes (rebase opcodes + slide).
function(add_dylib_guest variant)
    set(dir ${GUEST_DIR}/dylib_${variant})
    file(MAKE_DIRECTORY ${dir})
    set(cflags ${GUEST_TARGET} -nostdinc -isystem ${CLANG_RESOURCE_DIR}/include -isystem ${SDK_DIR} -O2 -Wall)
    set(link ${GUEST_LINK} -arch arm64 -platform_version macos 11.0 11.0 ${ARGN})
    set(src ${CMAKE_CURRENT_SOURCE_DIR}/guest/dylib)
    add_custom_command(
        OUTPUT ${dir}/main ${dir}/libgreet.dylib
        COMMAND ${GUEST_CLANG} ${cflags} -c ${src}/greet.c -o ${dir}/greet.o
        COMMAND ${GUEST_CLANG} ${cflags} -c ${src}/main.c -o ${dir}/main.o
        COMMAND ${link} -dylib -install_name @rpath/libgreet.dylib ${dir}/greet.o ${LIBSYSTEM_TBD}
                -o ${dir}/libgreet.dylib
        COMMAND ${link} ${dir}/main.o ${dir}/libgreet.dylib ${LIBSYSTEM_TBD} -rpath @executable_path
                -o ${dir}/main
        DEPENDS ${src}/greet.c ${src}/main.c ${SDK_HEADERS} ${LIBSYSTEM_TBD}
        COMMENT "Building arm64 dylib test (${variant})"
        VERBATIM)
    add_custom_target(guest_dylib_${variant} ALL DEPENDS ${dir}/main)
endfunction()
add_dylib_guest(chained -fixup_chains)
add_dylib_guest(opcodes)

# Objective-C across images: the dylib (chained fixups) defines a class the
# main program (classic opcodes) subclasses and extends.
set(_od ${GUEST_DIR}/objc_dylib)
set(_os ${CMAKE_CURRENT_SOURCE_DIR}/guest/objc_dylib)
file(MAKE_DIRECTORY ${_od})
set(_ocflags ${GUEST_TARGET} -nostdinc -isystem ${CLANG_RESOURCE_DIR}/include -isystem ${SDK_DIR} -O2 -Wall)
set(_olink ${GUEST_LINK} -arch arm64 -platform_version macos 11.0 11.0)
add_custom_command(
    OUTPUT ${_od}/main ${_od}/libshapes.dylib
    COMMAND ${GUEST_CLANG} ${_ocflags} -c ${_os}/shapes.m -o ${_od}/shapes.o
    COMMAND ${GUEST_CLANG} ${_ocflags} -c ${_os}/main.m -o ${_od}/main.o
    COMMAND ${_olink} -fixup_chains -dylib -install_name @rpath/libshapes.dylib ${_od}/shapes.o ${LIBSYSTEM_TBD}
            ${LIBOBJC_TBD} ${COREFOUNDATION_TBD} -o ${_od}/libshapes.dylib
    COMMAND ${_olink} ${_od}/main.o ${_od}/libshapes.dylib ${LIBSYSTEM_TBD} ${LIBOBJC_TBD} ${COREFOUNDATION_TBD} -rpath @executable_path
            -o ${_od}/main
    DEPENDS ${_os}/shapes.m ${_os}/shapes.h ${_os}/main.m ${SDK_HEADERS} ${LIBSYSTEM_TBD} ${LIBOBJC_TBD} ${COREFOUNDATION_TBD}
    COMMENT "Building arm64 Objective-C dylib test"
    VERBATIM)
add_custom_target(guest_objc_dylib ALL DEPENDS ${_od}/main)

# A universal binary with an x86_64 slice first, to prove slice selection.
if(LIPO)
    add_custom_command(
        OUTPUT ${GUEST_DIR}/fat_hello
        COMMAND ${GUEST_CLANG} -target x86_64-apple-macos11 -c ${CMAKE_CURRENT_SOURCE_DIR}/guest/x86_stub.S
                -o ${GUEST_DIR}/x86_stub.o
        COMMAND ${GUEST_LINK} -arch x86_64 -platform_version macos 11.0 11.0 -e _main
                ${GUEST_DIR}/x86_stub.o -o ${GUEST_DIR}/x86_stub
        COMMAND ${LIPO} -create ${GUEST_DIR}/x86_stub ${GUEST_hello} -output ${GUEST_DIR}/fat_hello
        DEPENDS ${GUEST_hello} ${CMAKE_CURRENT_SOURCE_DIR}/guest/x86_stub.S
        COMMENT "Building universal fat_hello"
        VERBATIM)
    add_custom_target(guest_fat_hello ALL DEPENDS ${GUEST_DIR}/fat_hello)
endif()

set(RUN ${CMAKE_CURRENT_SOURCE_DIR}/run_test.sh $<TARGET_FILE:boxarm>)

set(BOXARM_DARLING_EXECUTABLE "" CACHE FILEPATH "Run ARM64 conformance tests under this Darling executable")

if(BOXARM_DARLING_EXECUTABLE)
    add_sdk_guest(arm64_memory_bench guest/arm64_memory_bench.c
        CFLAGS -ffreestanding -fno-stack-protector)
    add_sdk_guest(pthread_cancel_wait guest/pthread_cancel_wait.c)
    add_sdk_guest(arm64_libm_leaf guest/arm64_libm_leaf.c
        CFLAGS -fno-builtin -fno-stack-protector)
    configure_file(run_test.sh run_test.sh COPYONLY)
    configure_file(run_darling_guest.sh run_darling_guest.sh COPYONLY)
endif()

function(add_darling_conformance_test name)
    add_test(NAME darling_${name}
        COMMAND ${CMAKE_CURRENT_BINARY_DIR}/run_test.sh
            ${CMAKE_CURRENT_BINARY_DIR}/run_darling_guest.sh ${ARGN})
    set_tests_properties(darling_${name} PROPERTIES
        ENVIRONMENT "BOXARM_DARLING_EXECUTABLE=${BOXARM_DARLING_EXECUTABLE};BOXARM_TEST=yes"
        LABELS darling
        RUN_SERIAL TRUE
        TIMEOUT 60)
endfunction()

function(add_conformance_test name)
    add_test(NAME ${name} COMMAND ${RUN} ${ARGN})
    if(BOXARM_DARLING_EXECUTABLE)
        add_darling_conformance_test(${name} ${ARGN})
    endif()
endfunction()

if(BOXARM_DARLING_EXECUTABLE)
    add_darling_conformance_test(pthread_cancel_wait 0 "canceled blocked thread\n" ${GUEST_pthread_cancel_wait})
    set_tests_properties(darling_pthread_cancel_wait PROPERTIES TIMEOUT 10)
    add_conformance_test(arm64_libm_leaf 0 "libm leaf: 0.50 4 1.00\n" ${GUEST_arm64_libm_leaf})
endif()

add_test(NAME hello COMMAND ${RUN} 0 "Hello, boxARM!\n" ${GUEST_hello})
add_test(NAME cmain_args COMMAND ${RUN} 42
    "argc=3\nargv[0]=${GUEST_cmain}\nargv[1]=foo\nargv[2]=bar baz\nfib(20)=6765\nsorted: 1 2 3 5 8 13 21\nenv BOXARM_TEST=yes\n"
    ${GUEST_cmain} foo "bar baz")
add_test(NAME cmain_opcodes COMMAND ${RUN} 42
    "argc=1\nargv[0]=${GUEST_cmain_opcodes}\nfib(20)=6765\ndescending: 21 13 8 5 3 2 1\n"
    ${GUEST_cmain_opcodes})
set_tests_properties(cmain_args PROPERTIES ENVIRONMENT "BOXARM_TEST=yes")
# Flat-namespace imports bind by name.
add_test(NAME flat_lookup COMMAND ${RUN} 0 "flat lookup ok\n" ${GUEST_imports})
add_test(NAME flat_lookup_chained COMMAND ${RUN} 0 "flat lookup ok\n" ${GUEST_imports_chained})

# Milestone 2
add_conformance_test(hello_libc 2
    "Hello from arm64! 2 + 3 = 5, pi ~ 3.14159, e ~ 2.71828\nputs works too\n" ${GUEST_hello_libc} a b)
set(SUITE_OUT "strings ok\nprintf ok\nconversions ok\nmemory ok\ncallbacks ok\nctype ok\nerrno ok\nfiles ok\ntime ok\nmath ok\nsetjmp ok\npthread ok\ngetopt ok\nsystem ok\natexit handler ran (121 checks, 0 failed)\n")
add_conformance_test(libc_suite 0 "${SUITE_OUT}" ${GUEST_libc_suite})
add_conformance_test(libc_suite_opcodes 0 "${SUITE_OUT}" ${GUEST_libc_suite_opcodes})
set_tests_properties(libc_suite libc_suite_opcodes PROPERTIES ENVIRONMENT "BOXARM_TEST=yes")
set(DATA ${CMAKE_CURRENT_SOURCE_DIR}/data)
add_test(NAME wc COMMAND ${RUN} 0
    "       4       9      45 ${DATA}/sample.txt\n       1       3      14 ${DATA}/small.txt\n       5      12      59 total\n"
    ${GUEST_wc} ${DATA}/sample.txt ${DATA}/small.txt)
add_test(NAME wc_lines COMMAND ${RUN} 0 "       4 ${DATA}/sample.txt\n" ${GUEST_wc} -l ${DATA}/sample.txt)
add_test(NAME missing_symbol COMMAND ${RUN} 127 "before the missing call\n" ${GUEST_missing})
add_test(NAME syscalls COMMAND ${RUN} 0 "getpid ok\nmmap ok\nfile ok\nENOENT ok\nlseek ok\ntimebase 125/3\nall ok\n"
    ${GUEST_syscalls})
add_conformance_test(posix_suite 0
    "regex ok\nfnmatch ok\ntsearch ok\nlocale/ids ok\nwctype ok\nwait ok\nselect/net ok\nputchar_unlocked ok\nstdio macros ok\n86 checks, 0 failed\n"
    ${GUEST_posix_suite} ${GUEST_DIR}/posix_suite.tmp)
add_conformance_test(signals 0
    "delivery ok\nmasks ok\nasync ok\nsigchld ok\nresethand ok\nsiglongjmp ok\n21 checks, 0 failed\n"
    ${GUEST_signals})
add_conformance_test(threads 0
    "create/join/atomics ok\ncond ok\nonce/mutex types ok\ntls/keys ok\nexit/detach ok\nattr/identity ok\nos_unfair_lock ok\n80 checks, 0 failed\n"
    ${GUEST_threads})
add_conformance_test(dispatch 0
    "queues ok\napply/once/_f ok\nsemaphore/after/group ok\ntargets/specific/suspend ok\nblocks ok\nsources ok\nmain queue ok\n47 checks, 0 failed\n"
    ${GUEST_dispatch})
add_conformance_test(objc_runtime 0
    "classes ok\nsignatures ok\nprotocols ok\nrefcount ok\nforwarding ok\nruntime classes ok\nobjects ok\nsynchronized ok\n86 checks, 0 failed\n"
    ${GUEST_objc_runtime})
add_conformance_test(objc_arc 0
    "strong/weak ok\nautorelease ok\nproperties ok\ndealloc order ok\nblocks ok\nthreads ok\n74 checks, 0 failed\n"
    ${GUEST_objc_arc})
add_test(NAME objc_dylib COMMAND ${RUN} 0
    "order: load:Shape ctor:lib load:Square ctor:main \nsquare with 4 sides, doubled 8, fromDylib 7, mine -1, secrets 1\nsuperclass Shape, instance size 40, same selector 1\n"
    ${GUEST_DIR}/objc_dylib/main)
set(DYLIB_OUT "hello main from the dylib (initialized=1)\ncounter=15 add=16 word=dylib fn=42\nafter store: add=101\n")
add_test(NAME dylib_chained COMMAND ${RUN} 0 "${DYLIB_OUT}" ${GUEST_DIR}/dylib_chained/main)
add_test(NAME dylib_opcodes COMMAND ${RUN} 0 "${DYLIB_OUT}" ${GUEST_DIR}/dylib_opcodes/main)
if(LIPO)
    add_test(NAME universal_binary COMMAND ${RUN} 0 "Hello, boxARM!\n" ${GUEST_DIR}/fat_hello)
endif()

# Optional: real Homebrew bottles (tools/fetch-bottles.py <prefix> bash pigz), e.g.
#   cmake -DBOXARM_BREW_PREFIX=$HOME/arm64-brew ..
set(BOXARM_BREW_PREFIX "" CACHE PATH "Homebrew prefix with arm64 bottles (bash, pigz) for extra tests")
if(BOXARM_BREW_PREFIX AND EXISTS ${BOXARM_BREW_PREFIX}/bin/bash)
    add_test(NAME brew_bash_smoke
        COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/brew/run_bash_smoke.sh $<TARGET_FILE:boxarm> ${BOXARM_BREW_PREFIX}/bin/bash
                ${CMAKE_CURRENT_SOURCE_DIR}/brew)
endif()
if(BOXARM_BREW_PREFIX AND EXISTS ${BOXARM_BREW_PREFIX}/bin/pigz)  # threads + libz
    add_test(NAME brew_pigz_smoke
        COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/brew/run_pigz_smoke.sh $<TARGET_FILE:boxarm> ${BOXARM_BREW_PREFIX}/bin/pigz
                ${CMAKE_CURRENT_BINARY_DIR}/pigz_smoke)
endif()

# The generic thunk table is generated from src/thunks/libsystem.thunks; keep
# the checked-in copy in step with the manifest and the headers.
find_program(PYTHON3 NAMES python3)
if(PYTHON3 AND GUEST_CLANG)
    add_test(NAME thunk_table_up_to_date
        COMMAND ${PYTHON3} -I ${PROJECT_SOURCE_DIR}/tools/gen-thunks.py --check --clang ${GUEST_CLANG}
                ${PROJECT_SOURCE_DIR}/src/thunks/libsystem.thunks ${CMAKE_CURRENT_SOURCE_DIR}/sdk/include
                ${PROJECT_SOURCE_DIR}/src/thunks/libsystem_generated.c)
endif()
