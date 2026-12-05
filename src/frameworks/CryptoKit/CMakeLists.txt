project(CryptoKit)

set(DYLIB_COMPAT_VERSION "1.0.0")
set(DYLIB_CURRENT_VERSION "1.0.0")

set(FRAMEWORK_VERSION "A")

# Swift-only: no headers. Stubs for the Swift symbols apps link against, so
# they get through dyld (see src/CryptoKit.c).
add_framework(CryptoKit
	FAT
	CURRENT_VERSION
	VERSION ${FRAMEWORK_VERSION}

	SOURCES
		src/CryptoKit.c

	DEPENDENCIES
		system
)
