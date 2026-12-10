project(VideoToolbox)

remove_sdk_framework(VideoToolbox)

set(DYLIB_COMPAT_VERSION "1.0.0")
set(DYLIB_CURRENT_VERSION "1.0.0")

set(FRAMEWORK_VERSION "A")

generate_sdk_framework(VideoToolbox
    VERSION ${FRAMEWORK_VERSION}
    HEADER "include/VideoToolbox"
)

set(VideoToolbox_sources
    src/VideoToolbox.m
    src/VTCompressionProperties.c
    src/FigMetalTransferHelper.m
)

add_framework(VideoToolbox
    FAT
    CURRENT_VERSION
    VERSION ${FRAMEWORK_VERSION}
    SOURCES ${VideoToolbox_sources}

    DEPENDENCIES
        system
        objc
        Foundation
)

if (BUILD_TARGET_ARM64)
    set(DYLIB_INSTALL_NAME "/System/Library/Frameworks/VideoToolbox.framework/Versions/${FRAMEWORK_VERSION}/VideoToolbox")
    add_darling_arm64_library(VideoToolbox_arm64 ${VideoToolbox_sources})
    target_link_libraries(VideoToolbox_arm64 PRIVATE
        system_arm64
        objc_arm64_firstpass
        CoreFoundation_arm64_firstpass
        Foundation_arm64_firstpass
        CFNetwork_arm64_firstpass)
    target_link_options(VideoToolbox_arm64 PRIVATE -Wl,-no_implicit_dylibs)
endif ()
