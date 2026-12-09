project(CoreVideo)

remove_sdk_framework(CoreVideo)

set(DYLIB_COMPAT_VERSION "1.2.0")
set(DYLIB_CURRENT_VERSION "1.5.0")

set(FRAMEWORK_VERSION "A")

include_directories(BEFORE ${CMAKE_CURRENT_BINARY_DIR})

generate_sdk_framework(CoreVideo
    VERSION ${FRAMEWORK_VERSION}
    HEADER "include/CoreVideo"
)

set(CoreVideo_sources
	    src/constants.c
	    src/stubs.c
        src/CVDisplayLink.mm
        src/CVPixelBuffer.c
)

add_framework(CoreVideo
    FAT
    CURRENT_VERSION
    VERSION ${FRAMEWORK_VERSION}

    SOURCES ${CoreVideo_sources}

    DEPENDENCIES
        system
        Foundation
        CoreFoundation
        CoreGraphics
        cxx
)

if (BUILD_TARGET_ARM64)
    set(DYLIB_INSTALL_NAME "/System/Library/Frameworks/CoreVideo.framework/Versions/${FRAMEWORK_VERSION}/CoreVideo")
    add_darling_arm64_library(CoreVideo_arm64_firstpass ${CoreVideo_sources})
    target_link_options(CoreVideo_arm64_firstpass PRIVATE -Wl,-flat_namespace -Wl,-undefined,suppress)
endif ()
