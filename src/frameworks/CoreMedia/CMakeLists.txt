project(CoreMedia)

remove_sdk_framework(CoreMedia)

set(DYLIB_COMPAT_VERSION "1.0.0")
set(DYLIB_CURRENT_VERSION "1.0.0")

set(FRAMEWORK_VERSION "A")

generate_sdk_framework(CoreMedia
    VERSION ${FRAMEWORK_VERSION}
    HEADER "include/CoreMedia"
)

set(CoreMedia_sources
        src/CoreMedia.c
        src/CMTime.c
        src/CMClock.c
        src/CMTimebase.c
        src/CMSampleBuffer.c
)

add_framework(CoreMedia
    FAT
    CURRENT_VERSION
    VERSION ${FRAMEWORK_VERSION}

    SOURCES ${CoreMedia_sources}

    DEPENDENCIES
        system
        Foundation
)

if (BUILD_TARGET_ARM64)
    set(DYLIB_INSTALL_NAME "/System/Library/Frameworks/CoreMedia.framework/Versions/${FRAMEWORK_VERSION}/CoreMedia")
    add_darling_arm64_library(CoreMedia_arm64_firstpass ${CoreMedia_sources})
    target_link_options(CoreMedia_arm64_firstpass PRIVATE -Wl,-flat_namespace -Wl,-undefined,suppress)
endif ()
