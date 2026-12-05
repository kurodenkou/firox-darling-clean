project(UniformTypeIdentifiers)

remove_sdk_framework(UniformTypeIdentifiers)

set(DYLIB_COMPAT_VERSION "1.0.0")
set(DYLIB_CURRENT_VERSION "709.0.0")

set(FRAMEWORK_VERSION "A")

generate_sdk_framework(UniformTypeIdentifiers
	VERSION ${FRAMEWORK_VERSION}
	HEADER "include/UniformTypeIdentifiers"
)


add_framework(UniformTypeIdentifiers
	FAT
	CURRENT_VERSION
	VERSION ${FRAMEWORK_VERSION}

	SOURCES
		src/UTType.m
		src/_UTConstantType.m
		src/_UTCoreType.m
		src/_UTRuntimeConstantType.m
		src/_UTTaggedType.m
		src/NSURL+UTAdditions.m
		src/NSItemProvider+UTType.m
		src/_UTCoreType+UTRefCounting.m
		src/NSString+UTAdditions.m
		src/UniformTypeIdentifiers.m

	DEPENDENCIES
		system
		objc
		Foundation
)

# The Swift overlay, /usr/lib/swift/libswiftUniformTypeIdentifiers.dylib,
# which Swift apps link: stubs for the symbols they use, so that they load
# (see swift/swiftUniformTypeIdentifiers.c). The other overlays come from
# src/external/swift; this one isn't there.
set(DYLIB_INSTALL_NAME "/usr/lib/swift/libswiftUniformTypeIdentifiers.dylib")
set(DYLIB_COMPAT_VERSION "1.0.0")
set(DYLIB_CURRENT_VERSION "876.2.200")
add_darling_library(swiftUniformTypeIdentifiers swift/swiftUniformTypeIdentifiers.c)
make_fat(swiftUniformTypeIdentifiers)
target_link_libraries(swiftUniformTypeIdentifiers system)
install(TARGETS swiftUniformTypeIdentifiers DESTINATION libexec/darling/usr/lib/swift)
