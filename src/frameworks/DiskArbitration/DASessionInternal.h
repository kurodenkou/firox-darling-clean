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

#ifndef _DA_SESSION_INTERNAL_H
#define _DA_SESSION_INTERNAL_H

#include <DiskArbitration/DiskArbitration.h>
#include <stdbool.h>

// Kinds of callbacks a session can register.
typedef enum {
	_kDACallbackDiskAppeared,
	_kDACallbackDiskDescriptionChanged,
	_kDACallbackDiskDisappeared,
	_kDACallbackDiskPeek,
	_kDACallbackDiskMountApproval,
	_kDACallbackDiskUnmountApproval,
	_kDACallbackDiskEjectApproval,
} _DACallbackKind;

void _DASessionRegisterCallback(DASessionRef session, _DACallbackKind kind,
		CFDictionaryRef match, CFArrayRef watch, CFIndex order,
		void *callback, void *context);

// Calls function(info) on the session's run loop or dispatch queue, as
// macOS delivers DiskArbitration callbacks. Returns false, without calling
// it, if the session isn't scheduled (macOS never delivers those).
bool _DASessionDeliver(DASessionRef session, void (*function)(void *info), void *info);

#endif
