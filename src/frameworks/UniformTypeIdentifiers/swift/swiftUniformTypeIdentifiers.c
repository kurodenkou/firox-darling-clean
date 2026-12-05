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

// /usr/lib/swift/libswiftUniformTypeIdentifiers.dylib: the Swift overlay of
// UniformTypeIdentifiers, which Swift apps link (Orion 1.1.4 and its
// helpers). This stub exports the symbols they use, so that dyld can bind
// them and the app loads. Nothing here works yet: functions return NULL
// (STUB_VERBOSE=1 logs each call), and the type descriptor is zero-filled.
// See CryptoKit's stub (src/frameworks/CryptoKit/src/CryptoKit.c) for how the
// Swift-mangled names are given.

#include <stdio.h>
#include <stdlib.h>

#define FW_EXPORT __attribute__((visibility("default")))

static int verbose = 0;

__attribute__((constructor))
static void initme(void) {
	verbose = getenv("STUB_VERBOSE") != NULL;
}

#define STUB_FUNCTION(cname, symbol, what) \
	FW_EXPORT void *cname(void) __asm__("_" symbol); \
	void *cname(void) { \
		if (verbose) puts("STUB: swiftUniformTypeIdentifiers " what " called"); \
		return NULL; \
	}

#define STUB_DATA(cname, symbol) \
	FW_EXPORT const unsigned char cname[64] __asm__("_" symbol) = { 0 };

// UTType (the Swift struct)
STUB_FUNCTION(UTType_metadata, "$s22UniformTypeIdentifiers6UTTypeVMa", "UTType metadata accessor")
STUB_DATA(UTType_descriptor, "$s22UniformTypeIdentifiers6UTTypeVMn")

// UTType's static properties
STUB_FUNCTION(UTType_html, "$s22UniformTypeIdentifiers6UTTypeV4htmlACvgZ", "UTType.html")
STUB_FUNCTION(UTType_icns, "$s22UniformTypeIdentifiers6UTTypeV4icnsACvgZ", "UTType.icns")
STUB_FUNCTION(UTType_jpeg, "$s22UniformTypeIdentifiers6UTTypeV4jpegACvgZ", "UTType.jpeg")
STUB_FUNCTION(UTType_png, "$s22UniformTypeIdentifiers6UTTypeV3pngACvgZ", "UTType.png")
STUB_FUNCTION(UTType_text, "$s22UniformTypeIdentifiers6UTTypeV4textACvgZ", "UTType.text")
STUB_FUNCTION(UTType_webArchive, "$s22UniformTypeIdentifiers6UTTypeV10webArchiveACvgZ", "UTType.webArchive")

// What swiftc emits for every overlay, and apps import weakly to make the
// linker keep it
STUB_DATA(force_load, "_swift_FORCE_LOAD_$_swiftUniformTypeIdentifiers")
