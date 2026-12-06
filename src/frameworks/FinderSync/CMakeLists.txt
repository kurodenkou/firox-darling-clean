project(FinderSync)

remove_sdk_framework(FinderSync)
set(DYLIB_COMPAT_VERSION "1.0.0")
set(DYLIB_CURRENT_VERSION "1.0.0")

generate_sdk_framework(FinderSync VERSION A HEADER "include/FinderSync")

include_directories("${CMAKE_CURRENT_SOURCE_DIR}/include")

add_framework(FinderSync FAT CURRENT_VERSION VERSION A
    SOURCES FIFinderSyncController.m
    DEPENDENCIES system objc Foundation
)

if (BUILD_TARGET_ARM64)
    set(DYLIB_INSTALL_NAME "/System/Library/Frameworks/FinderSync.framework/Versions/A/FinderSync")
    add_darling_arm64_library(FinderSync_arm64_firstpass FIFinderSyncController.m)
    target_link_options(FinderSync_arm64_firstpass PRIVATE -Wl,-flat_namespace -Wl,-undefined,suppress)
endif()
