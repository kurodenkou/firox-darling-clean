/*
 This file is part of Darling.

 Copyright (C) 2026 Darling Developers

 Darling is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.

 Darling is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with Darling.  If not, see <http://www.gnu.org/licenses/>.
*/

#ifndef ARM64_JIT_H
#define ARM64_JIT_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

// Forward-declared opaque handle.
struct arm64_jit_context;

/**
 * All segment mappings from the arm64 Mach-O.
 * Populated by load_arm64_segments() in loader.c (same template as load64).
 */
struct arm64_segment_mapping {
    uint64_t  vmaddr;
    uint64_t  vmsize;
    uint64_t  fileoff;      // within the already-opened fd
    uint64_t  filesize;
    uintptr_t host_base;    // where we mmap'd it in our process
};

struct arm64_load_info {
    uint8_t*  mapped_header;          // pointer to the mach_header_64 in memory
    uint64_t  slide;                  // ASLR slide
    uint64_t  entry_point;            // LC_UNIXTHREAD or LC_MAIN entry (already slid)
    uint64_t  stack_top;              // top of the guest stack (VM address)
    uint64_t  stack_size;             // from LC_MAIN or default
    uint8_t*  stack_host_addr;        // host pointer to the stack allocation
    uint64_t  stack_alloc_size;       // size of the stack allocation

    const char* root_path;
    char** argv;
    char** envp;
    struct arm64_segment_mapping* segments;
    int                          nsegments;

    // For dyld bootstrap: path to the arm64 dyld
    const char* dyld_path;
    struct arm64_load_info* dyld_info;  // if we loaded dyld too
};

/**
 * Create an arm64 JIT context from the loaded segments.
 * Returns NULL on failure.
 */
struct arm64_jit_context* arm64_jit_create(const struct arm64_load_info* info);

/**
 * Run the JIT.  Returns false only on an internal error;
 * normal exit (guest calls SVC #1 for exit) is signalled through the SVC handler.
 */
bool arm64_jit_run(struct arm64_jit_context* ctx);

/**
 * Destroy the JIT context.
 */
void arm64_jit_destroy(struct arm64_jit_context* ctx);

/**
 * Register a trampoline page for HostCall (framework-stub transitions).
 * guest_addr must point to a page mapped into the guest's address space
 * that Dynarmic will intercept on BLR/RET.
 */
bool arm64_jit_register_hostcall_page(struct arm64_jit_context* ctx,
                                      uint64_t guest_addr,
                                      uint64_t size);

#ifdef __cplusplus
}
#endif

#endif // ARM64_JIT_H