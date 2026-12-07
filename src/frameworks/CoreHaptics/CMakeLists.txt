project(CoreHaptics)

remove_sdk_framework(CoreHaptics)

set(FRAMEWORK_VERSION "A")
set(DYLIB_COMPAT_VERSION "1.0.0")
set(DYLIB_CURRENT_VERSION "1.0.0")

generate_sdk_framework(CoreHaptics
    VERSION ${FRAMEWORK_VERSION}
    HEADER "include/CoreHaptics"
)

add_framework(CoreHaptics
    FAT
    CURRENT_VERSION
    VERSION ${FRAMEWORK_VERSION}
    SOURCES src/CoreHaptics.m
    DEPENDENCIES Foundation system
)
target_include_directories(CoreHaptics PRIVATE include)
