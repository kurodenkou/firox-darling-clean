project(system_coreservices)

cmake_minimum_required(VERSION 3.13)

set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -nostdinc -D__DARWIN_UNIX03 -fPIC -w")

set(DYLIB_INSTALL_NAME "/usr/lib/system/libsystem_coreservices.dylib")
if (BUILD_TARGET_ARM64)
	add_darling_arm64_library(system_coreservices_arm64_firstpass dirhelper.c NSSystemDirectories.c sysdir.c)
	target_link_options(system_coreservices_arm64_firstpass PRIVATE -Wl,-flat_namespace -Wl,-undefined,suppress)
endif ()

add_darling_library(system_coreservices SHARED dirhelper.c NSSystemDirectories.c sysdir.c)
target_link_libraries(system_coreservices PRIVATE system_c system_dyld platform system_pthread system_kernel)
make_fat(system_coreservices)

install(TARGETS system_coreservices DESTINATION libexec/darling/usr/lib/system)
