project(Accessibility)

remove_sdk_framework(Accessibility)

set(FRAMEWORK_VERSION "A")
set(DYLIB_COMPAT_VERSION "1.0.0")
set(DYLIB_CURRENT_VERSION "1.0.0")

generate_sdk_framework(Accessibility
    VERSION ${FRAMEWORK_VERSION}
    HEADER "include/Accessibility"
)

add_framework(Accessibility
    FAT
    CURRENT_VERSION
    TARGET_NAME AccessibilityFramework
    VERSION ${FRAMEWORK_VERSION}
    SOURCES src/AXCustomContent.m src/AXSettings.m
    DEPENDENCIES Foundation system
)
target_include_directories(AccessibilityFramework PRIVATE include)
