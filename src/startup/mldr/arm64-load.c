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

// C file: provides load_arm64_segments() — exactly the same Mach-O
// segment mapping logic as load64(), generated from the same template.
// arm64 Mach-O uses the same mach_header_64 / segment_command_64 format
// as x86_64, so the loader template is identical.

#include <stdint.h>
#include <mach-o/loader.h>
#include <mach-o/fat.h>

// Needed by loader.c
#include "loader.h"

#define GEN_64BIT
// Rename the generated function so it doesn't collide with load64
#define FUNCTION_NAME load_arm64_segments
#define SEGMENT_STRUCT segment_command_64
#define SEGMENT_COMMAND LC_SEGMENT_64
#define MACH_HEADER_STRUCT mach_header_64
#define SECTION_STRUCT section_64
#define MAP_EXTRA 0

#include "loader.c"