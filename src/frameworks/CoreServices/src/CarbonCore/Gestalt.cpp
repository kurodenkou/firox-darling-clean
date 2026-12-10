/*
This file is part of Darling.

Copyright (C) 2012-2013 Lubos Dolezel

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

#include <CarbonCore/MacErrors.h>
#include <CarbonCore/Gestalt.h>
#include <CoreFoundation/CFPriv.h>
#include <CoreFoundation/CFString.h>
#include <algorithm>
#include <cstdio>
#include <sys/sysctl.h>

OSStatus Gestalt(uint32_t type, int* value)
{
	if (!value)
		return paramErr;

	switch (type)
	{
	case 'ramm':
	{
		uint64_t bytes;
		size_t size = sizeof(bytes);
		if (sysctlbyname("hw.memsize", &bytes, &size, nullptr, 0) || size != sizeof(bytes))
			return gestaltUnknownErr;
		*value = bytes / (1024 * 1024);
		break;
	}
	case gestaltSystemVersion:
	case gestaltSystemVersionMajor:
	case gestaltSystemVersionMinor:
	case gestaltSystemVersionPatch:
	{
		CFDictionaryRef systemVersion = _CFCopySystemVersionDictionary();
		if (!systemVersion)
			return gestaltUnknownErr;
		auto productVersion = static_cast<CFStringRef>(
			CFDictionaryGetValue(systemVersion, CFSTR("ProductVersion")));
		char version[32];
		bool valid = productVersion && CFGetTypeID(productVersion) == CFStringGetTypeID() &&
			CFStringGetCString(productVersion, version, sizeof(version), kCFStringEncodingASCII);
		CFRelease(systemVersion);
		unsigned int major = 0, minor = 0, patch = 0;
		if (!valid || sscanf(version, "%u.%u.%u", &major, &minor, &patch) < 2)
			return gestaltUnknownErr;

		if (type == gestaltSystemVersion)
			*value = (std::min(major / 10, 9u) << 12) | ((major % 10) << 8) |
			         (std::min(minor, 9u) << 4) | std::min(patch, 9u);
		else if (type == gestaltSystemVersionMajor)
			*value = major;
		else if (type == gestaltSystemVersionMinor)
			*value = minor;
		else if (type == gestaltSystemVersionPatch)
			*value = patch;
		break;
	}
	case gestaltSysArchitecture:
#ifdef __powerpc__
		*value = gestaltPowerPC;
#elif defined(__x86_64__) || defined(__i386__)
		*value = gestaltIntel;
#endif
		break;
	default:
		*value = 0;
		return unimpErr;
	}
	return 0;
}
