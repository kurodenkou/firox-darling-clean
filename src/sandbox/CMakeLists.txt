project(libsandbox)

set(DYLIB_INSTALL_NAME "/usr/lib/system/libsystem_sandbox.dylib")
if (BUILD_TARGET_ARM64)
	add_darling_arm64_library(system_sandbox_arm64_firstpass sandbox.c)
	target_link_options(system_sandbox_arm64_firstpass PRIVATE -Wl,-flat_namespace -Wl,-undefined,suppress)
endif ()
add_circular(system_sandbox FAT
	SOURCES
	sandbox.c

	SIBLINGS
		system_dyld
	DEPENDENCIES
		system_c
		system_kernel
		system_malloc
)

install(TARGETS system_sandbox DESTINATION libexec/darling/usr/lib/system)
