project(CFOpenDirectory)

remove_sdk_framework(CFOpenDirectory)

set(DYLIB_COMPAT_VERSION "1.0.0")
set(DYLIB_CURRENT_VERSION "1.0.0")

set(FRAMEWORK_VERSION "A")

get_path_preframework(opendirectory_developer_path)
append_path_sdk_subframework(${opendirectory_developer_path} opendirectory_developer_path OpenDirectory
    VERSION ${FRAMEWORK_VERSION}
)

generate_sdk_subframework(CFOpenDirectory
    VERSION ${FRAMEWORK_VERSION}
    HEADER "include/CFOpenDirectory"
	BASE_PATH ${opendirectory_developer_path}
)

add_framework(CFOpenDirectory
	FAT
	CURRENT_VERSION
	VERSION ${FRAMEWORK_VERSION}

	SOURCES
		src/CFOpenDirectory.c
		src/constants.c

	DEPENDENCIES
		system
		CoreFoundation
)

if (BUILD_TARGET_ARM64)
    set(DYLIB_INSTALL_NAME "/System/Library/Frameworks/CFOpenDirectory.framework/Versions/${FRAMEWORK_VERSION}/CFOpenDirectory")
    add_darling_arm64_library(CFOpenDirectory_arm64 src/CFOpenDirectory.c src/constants.c)
    target_link_libraries(CFOpenDirectory_arm64 PRIVATE
        system_arm64 CoreFoundation_arm64_firstpass)
    target_link_options(CFOpenDirectory_arm64 PRIVATE -Wl,-flat_namespace -Wl,-undefined,suppress)
endif ()
