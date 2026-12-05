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

// CryptoKit is a Swift-only framework. This stub exports the Swift symbols
// apps link against (Orion 1.1.4: SHA-256, SHA-512, Insecure.SHA1, HMAC and
// SymmetricKey), so that dyld can bind them and the app loads. Nothing here
// works yet: functions return NULL (STUB_VERBOSE=1 logs each call), and type
// and conformance descriptors are zero-filled.
//
// The symbols' names are Swift-mangled, with a '$' C can't spell, so each is
// given its exact name with an asm label ("_" is the Mach-O symbol prefix).
// Add a symbol: STUB_FUNCTION for functions (mangled names ending in Ma, fC,
// F, FZ, vg ...), STUB_DATA for descriptors (Mn, Mc, N, Mp, WP ...).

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
		if (verbose) puts("STUB: CryptoKit " what " called"); \
		return NULL; \
	}

#define STUB_DATA(cname, symbol) \
	FW_EXPORT const unsigned char cname[64] __asm__("_" symbol) = { 0 };

// SymmetricKey
STUB_FUNCTION(SymmetricKey_init_data, "$s9CryptoKit12SymmetricKeyV4dataACx_tc10Foundation15ContiguousBytesRzlufC",
	"SymmetricKey.init(data:)")
STUB_FUNCTION(SymmetricKey_metadata, "$s9CryptoKit12SymmetricKeyVMa", "SymmetricKey metadata accessor")

// HMAC and its result
STUB_FUNCTION(HMAC_authenticationCode,
	"$s9CryptoKit4HMACV18authenticationCode3for5usingAA020HashedAuthenticationE0VyxGqd___AA12SymmetricKeyVt10Foundation12DataProtocolRd__lFZ",
	"HMAC.authenticationCode(for:using:)")
STUB_DATA(HashedAuthenticationCode_descriptor, "$s9CryptoKit24HashedAuthenticationCodeVMn")
STUB_DATA(HashedAuthenticationCode_ContiguousBytes, "$s9CryptoKit24HashedAuthenticationCodeVyxG10Foundation15ContiguousBytesAAMc")

// SHA256
STUB_FUNCTION(SHA256_metadata, "$s9CryptoKit6SHA256VMa", "SHA256 metadata accessor")
STUB_DATA(SHA256_descriptor, "$s9CryptoKit6SHA256VMn")
STUB_DATA(SHA256_HashFunction, "$s9CryptoKit6SHA256VAA12HashFunctionAAMc")

// SHA512
STUB_FUNCTION(SHA512_metadata, "$s9CryptoKit6SHA512VMa", "SHA512 metadata accessor")
STUB_DATA(SHA512_descriptor, "$s9CryptoKit6SHA512VMn")
STUB_DATA(SHA512_HashFunction, "$s9CryptoKit6SHA512VAA12HashFunctionAAMc")

// Insecure.SHA1
STUB_FUNCTION(Insecure_SHA1_metadata, "$s9CryptoKit8InsecureO4SHA1VMa", "Insecure.SHA1 metadata accessor")
STUB_DATA(Insecure_SHA1_descriptor, "$s9CryptoKit8InsecureO4SHA1VMn")
STUB_DATA(Insecure_SHA1_HashFunction, "$s9CryptoKit8InsecureO4SHA1VAA12HashFunctionAAMc")
