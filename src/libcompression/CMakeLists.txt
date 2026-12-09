project(compression)

set(DYLIB_INSTALL_NAME "/usr/lib/libcompression.dylib")
set(DYLIB_COMPAT_VERSION "1.0.0")
set(DYLIB_CURRENT_VERSION "1.0.0")

add_darling_library(compression
	src/compression.c
)
make_fat(compression)
target_link_libraries(compression system)

if (ENABLE_APPLE_WEBKIT)
    set(brotli_dir "${CMAKE_SOURCE_DIR}/src/external/webkit-runtime/brotli/c")
    if (NOT EXISTS "${brotli_dir}/include/brotli/encode.h")
        message(FATAL_ERROR "The optional Apple WebKit build requires the Brotli submodule")
    endif ()
    file(GLOB brotli_sources CONFIGURE_DEPENDS
        "${brotli_dir}/common/*.c" "${brotli_dir}/dec/*.c" "${brotli_dir}/enc/*.c")

    target_sources(compression PRIVATE ${brotli_sources})
    target_include_directories(compression PRIVATE "${brotli_dir}/include")
    target_compile_definitions(compression PRIVATE DARLING_COMPRESSION_BROTLI)

    if (BUILD_TARGET_ARM64)
        add_darling_arm64_library(compression_arm64 src/compression.c ${brotli_sources})
        target_include_directories(compression_arm64 PRIVATE "${brotli_dir}/include")
        target_compile_definitions(compression_arm64 PRIVATE DARLING_COMPRESSION_BROTLI)
        target_link_libraries(compression_arm64 PRIVATE system_arm64_firstpass)
    endif ()
endif ()

install(TARGETS compression DESTINATION libexec/darling/usr/lib)
