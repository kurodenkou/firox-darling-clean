project(QuickLookUI)

remove_sdk_framework(QuickLookUI)

set(DYLIB_COMPAT_VERSION "1.0.0")
set(DYLIB_CURRENT_VERSION "1.0.0")

set(FRAMEWORK_VERSION "A")

generate_sdk_framework(QuickLookUI
    VERSION ${FRAMEWORK_VERSION}
    HEADER "include/QuickLookUI"
)

include_directories(
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# Apps built for macOS 10.15 and later link QuickLookUI directly; older ones
# get these classes through Quartz, which re-exports this framework.
add_framework(QuickLookUI
    FAT
    CURRENT_VERSION
    VERSION ${FRAMEWORK_VERSION}

    SOURCES
        src/QLPreviewItem.m
        src/QLPreviewPanel.m
        src/QLPreviewView.m

    DEPENDENCIES
        system
        objc
        Foundation
        AppKit
)
