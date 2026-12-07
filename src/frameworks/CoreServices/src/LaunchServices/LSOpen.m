/*
This file is part of Darling.

Copyright (C) 2020 Lubos Dolezel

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


#include <LaunchServices/LaunchServices.h>
#include <CarbonCore/MacErrors.h>
#include <limits.h>
#include <spawn.h>
#include <crt_externs.h>

static OSStatus launchApplicationBundle(CFURLRef url, CFArrayRef arguments)
{
	CFBundleRef bundle = CFBundleCreate(NULL, url);
	if (!bundle)
		return kLSApplicationNotFoundErr;
	CFURLRef executable = CFBundleCopyExecutableURL(bundle);
	CFRelease(bundle);
	if (!executable)
		return kLSNoExecutableErr;

	char path[PATH_MAX];
	Boolean gotPath = CFURLGetFileSystemRepresentation(executable, true, (UInt8 *)path, sizeof(path));
	CFRelease(executable);
	if (!gotPath)
		return kLSNoExecutableErr;

	CFIndex count = arguments ? CFArrayGetCount(arguments) : 0;
	char **argv = calloc((size_t)count + 2, sizeof(*argv));
	if (!argv)
		return memFullErr;
	argv[0] = path;

	OSStatus status = noErr;
	for (CFIndex i = 0; i < count; i++) {
		CFStringRef argument = CFArrayGetValueAtIndex(arguments, i);
		if (CFGetTypeID(argument) != CFStringGetTypeID()) {
			status = paramErr;
			break;
		}
		CFIndex capacity = CFStringGetMaximumSizeForEncoding(CFStringGetLength(argument), kCFStringEncodingUTF8);
		if (capacity < 0 || capacity == LONG_MAX) {
			status = paramErr;
			break;
		}
		argv[i + 1] = malloc((size_t)capacity + 1);
		if (!argv[i + 1]) {
			status = memFullErr;
			break;
		}
		if (!CFStringGetCString(argument, argv[i + 1], capacity + 1, kCFStringEncodingUTF8)) {
			status = paramErr;
			break;
		}
	}

	if (status == noErr && posix_spawn(NULL, path, NULL, NULL, argv, *_NSGetEnviron()) != 0)
		status = kLSNoExecutableErr;
	for (CFIndex i = 0; i < count; i++)
		free(argv[i + 1]);
	free(argv);
	return status;
}

extern CFURLRef _LSCopyRegisteredApplicationURLForRef(const FSRef* reference);

static OSStatus openNonFileURL(CFURLRef url, LSRolesMask role, const LSApplicationParameters *params)
{
	if (params && params->argv && CFArrayGetCount(params->argv))
		return unimpErr;

	CFURLRef application = (params && params->application)
		? _LSCopyRegisteredApplicationURLForRef(params->application)
		: LSCopyDefaultApplicationURLForURL(url, role, NULL);
	if (!application)
		return kLSApplicationNotFoundErr;

	const void *item = url;
	CFArrayRef items = CFArrayCreate(NULL, &item, 1, &kCFTypeArrayCallBacks);
	if (!items) {
		CFRelease(application);
		return memFullErr;
	}

	LSLaunchURLSpec spec = {
		.appURL = application,
		.itemURLs = items,
	};
	OSStatus status = LSOpenFromURLSpec(&spec, NULL);
	CFRelease(items);
	CFRelease(application);
	return status;
}

OSStatus
LSOpenURLsWithRole(
  CFArrayRef inURLs,
  LSRolesMask inRole,
  const AEKeyDesc * inAEParam,
  const LSApplicationParameters * inAppParams,
  ProcessSerialNumber * outPSNs,
  CFIndex inMaxPSNCount)
{
	if (!inURLs)
		return paramErr;
	if (inAEParam || outPSNs)
		return unimpErr;

	for (CFIndex i = 0; i < CFArrayGetCount(inURLs); i++) {
		CFURLRef url = CFArrayGetValueAtIndex(inURLs, i);
		CFStringRef scheme = CFURLCopyScheme(url);
		Boolean nonFile = scheme && CFStringCompare(scheme, CFSTR("file"), kCFCompareCaseInsensitive) != kCFCompareEqualTo;
		if (scheme)
			CFRelease(scheme);
		if (nonFile) {
			OSStatus status = openNonFileURL(url, inRole, inAppParams);
			if (status != noErr)
				return status;
			continue;
		}
		if (inAppParams && inAppParams->application)
			return unimpErr;
		CFStringRef extension = CFURLCopyPathExtension(url);
		Boolean isBundle = extension && CFStringCompare(extension, CFSTR("app"), kCFCompareCaseInsensitive) == kCFCompareEqualTo;
		if (extension)
			CFRelease(extension);
		if (!isBundle)
			return unimpErr;
		OSStatus status = launchApplicationBundle(url, inAppParams ? inAppParams->argv : NULL);
		if (status != noErr)
			return status;
	}
	return noErr;
}

OSStatus
LSOpenItemsWithRole(
  const FSRef * inItems,
  CFIndex inItemCount,
  LSRolesMask inRole,
  const AEKeyDesc * inAEParam,
  const LSApplicationParameters * inAppParams,
  ProcessSerialNumber * outPSNs,
  CFIndex inMaxPSNCount)
{

	CFURLRef* urls = (CFURLRef*) malloc(inItemCount * sizeof(CFURLRef));

	for (CFIndex i = 0; i < inItemCount; i++)
	{
		char path[4096];

		OSStatus status = FSRefMakePath(&inItems[i], (UInt8*) path, sizeof(path)-1);
		if (status != noErr)
		{
			for (CFIndex j; j < i; j++)
				CFRelease(urls[j]);
			free(urls);
			return status;
		}

		CFStringRef urlStr = CFStringCreateWithCString(NULL, path, kCFStringEncodingUTF8);
		urls[i] = CFURLCreateWithFileSystemPath(NULL, urlStr, kCFURLPOSIXPathStyle, FALSE);
		CFRelease(urlStr);
	}

	CFArrayRef urlArray = CFArrayCreate(NULL, (const void**) urls, inItemCount, &kCFTypeArrayCallBacks);
	for (CFIndex i; i < inItemCount; i++)
		CFRelease(urls[i]);
	free(urls);

	OSStatus status = LSOpenURLsWithRole(urlArray, inRole, inAEParam, inAppParams, outPSNs, inMaxPSNCount);

	CFRelease(urlArray);

	return status;
}

OSStatus LSOpenFSRef(const FSRef *inRef, FSRef *outLaunchedRef)
{
	char path[4096];

	OSStatus status = FSRefMakePath(inRef, (UInt8*) path, sizeof(path)-1);
	if (status != noErr)
		return status;

	CFStringRef urlStr = CFStringCreateWithCString(NULL, path, kCFStringEncodingUTF8);
	CFURLRef url = CFURLCreateWithFileSystemPath(NULL, urlStr, kCFURLPOSIXPathStyle, FALSE);
	CFRelease(urlStr);
	
	CFURLRef launchedUrl;
	status = LSOpenCFURLRef(url, &launchedUrl);

	CFRelease(url);

	if (status != noErr)
		return status;

	if (outLaunchedRef)
	{
		CFStringRef path = CFURLCopyFileSystemPath(launchedUrl, kCFURLPOSIXPathStyle);
		status = FSPathMakeRef((const UInt8*) CFStringGetCStringPtr(path, kCFStringEncodingUTF8), outLaunchedRef, NULL);
		CFRelease(path);
	}
	
	CFRelease(launchedUrl);
	return status;
}

OSStatus LSOpenCFURLRef(CFURLRef inURL, CFURLRef *outLaunchedURL)
{
	OSStatus ret;
	LSLaunchURLSpec spec;

	memset(&spec, 0, sizeof(spec));

	spec.itemURLs = CFArrayCreate(kCFAllocatorDefault, (const void**)&inURL, 1, NULL);
	ret = LSOpenFromURLSpec(&spec, outLaunchedURL);
	CFRelease(spec.itemURLs);
	
	return ret;
}

/*
OSStatus LSOpenApplication(const LSApplicationParameters *appParams, ProcessSerialNumber *outPSN)
{

}
*/

/*
OSStatus
LSOpenFromURLSpec(
  const LSLaunchURLSpec * inLaunchSpec,
  _Nullable CFURLRef *_Nullable outLaunchedURL)
{
}
*/
