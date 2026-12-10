project(IOSurface)

remove_sdk_framework(IOSurface)

set(DYLIB_COMPAT_VERSION "1.0.0")
set(DYLIB_CURRENT_VERSION "1.0.0")

set(FRAMEWORK_VERSION "A")

generate_sdk_framework(IOSurface
    VERSION ${FRAMEWORK_VERSION}
    HEADER "include/IOSurface"
)

set(IOSurface_sources
    src/stubs.m
    src/api.m
    src/constants.m
    src/IOSurfaceObjC.m
)

add_framework(IOSurface
    FAT
    CURRENT_VERSION
    VERSION ${FRAMEWORK_VERSION}
    SOURCES ${IOSurface_sources}

    DEPENDENCIES
        system
        objc
        Foundation
        IOKit
)

if (BUILD_TARGET_ARM64)
    set(DYLIB_INSTALL_NAME "/System/Library/Frameworks/IOSurface.framework/Versions/${FRAMEWORK_VERSION}/IOSurface")
    add_darling_arm64_library(IOSurface_arm64 ${IOSurface_sources})
    target_link_libraries(IOSurface_arm64 PRIVATE
        system_arm64
        objc_arm64_firstpass
        CoreFoundation_arm64_firstpass
        Foundation_arm64_firstpass
        CFNetwork_arm64_firstpass
        IOKit_arm64_firstpass)
    target_link_options(IOSurface_arm64 PRIVATE -Wl,-no_implicit_dylibs)
endif ()
