project(ImageIO)

remove_sdk_framework(ImageIO)

set(DYLIB_COMPAT_VERSION "1.0.0")
set(DYLIB_CURRENT_VERSION "1.0.0")

set(FRAMEWORK_VERSION "A")

generate_sdk_framework(ImageIO
    VERSION ${FRAMEWORK_VERSION}
    HEADER "include/ImageIO"
)

set(ImageIO_sources
	    src/CGImageDestination.m
	    src/CGImageProperties.m
	    src/CGImageSource.m
)

add_framework(ImageIO
    FAT
    CURRENT_VERSION
    VERSION ${FRAMEWORK_VERSION}

    SOURCES ${ImageIO_sources}

    DEPENDENCIES
        system
        objc
        Foundation
	    CoreFoundation
	    Onyx2D # Should be independent?
)

if (BUILD_TARGET_ARM64)
	set(DYLIB_INSTALL_NAME "/System/Library/Frameworks/ImageIO.framework/Versions/${FRAMEWORK_VERSION}/ImageIO")
	add_darling_arm64_library(ImageIO_arm64_firstpass ${ImageIO_sources})
	target_link_options(ImageIO_arm64_firstpass PRIVATE -Wl,-flat_namespace -Wl,-undefined,suppress)
endif ()
