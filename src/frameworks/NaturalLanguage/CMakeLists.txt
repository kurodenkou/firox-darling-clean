project(NaturalLanguage)

set(DYLIB_COMPAT_VERSION "1.0.0")
set(DYLIB_CURRENT_VERSION "114.0.0")

set(FRAMEWORK_VERSION "A")

generate_sdk_framework(NaturalLanguage
    VERSION ${FRAMEWORK_VERSION}
    HEADER "include/NaturalLanguage"
)

include_directories(
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# Only what apps link against so far (Orion 1.1.4: NLLanguageRecognizer),
# enough for them to load. /usr/lib/swift/libswiftNaturalLanguage.dylib
# links this framework (weakly) too.
add_framework(NaturalLanguage
    FAT
    CURRENT_VERSION
    VERSION ${FRAMEWORK_VERSION}

    SOURCES
        src/NLLanguageRecognizer.m

    DEPENDENCIES
        system
        objc
        Foundation
)
