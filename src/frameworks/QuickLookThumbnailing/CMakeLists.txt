project(QuickLookThumbnailing)

remove_sdk_framework(QuickLookThumbnailing)

set(FRAMEWORK_VERSION "A")
set(DYLIB_COMPAT_VERSION "1.0.0")
set(DYLIB_CURRENT_VERSION "1.0.0")

generate_sdk_framework(QuickLookThumbnailing
    VERSION ${FRAMEWORK_VERSION}
    HEADER "include/QuickLookThumbnailing"
)

add_framework(QuickLookThumbnailing
    FAT
    CURRENT_VERSION
    VERSION ${FRAMEWORK_VERSION}
    SOURCES src/QuickLookThumbnailing.m
    DEPENDENCIES Foundation AppKit QuickLook CoreGraphics system
)
target_include_directories(QuickLookThumbnailing PRIVATE include)
