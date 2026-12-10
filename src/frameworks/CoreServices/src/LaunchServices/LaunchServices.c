/*
 This file is part of Darling.

 Copyright (C) 2019 Lubos Dolezel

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
#include <LaunchServices/LaunchServicesPriv.h>
#include <stdio.h>
#include <stdlib.h>
#include <crt_externs.h>
#include <limits.h>
#include <spawn.h>
#include <launch_priv.h>
#include <xpc/xpc.h>

static void get_main_executable_info(CFURLRef appURL, CFStringRef *exec, CFStringRef *bundleName);

OSStatus LSRegisterFSRef(const FSRef* ref, Boolean update)
{
	if (!ref)
		return paramErr;
	UInt8 path[PATH_MAX];
	OSStatus status = FSRefMakePath(ref, path, sizeof(path));
	if (status)
		return status;
	CFURLRef url = CFURLCreateFromFileSystemRepresentation(NULL, path, strlen((const char*) path), true);
	if (!url)
		return memFullErr;
	status = LSRegisterURL(url, update);
	CFRelease(url);
	return status;
}

OSStatus LSRegisterURL(CFURLRef inURL, Boolean inUpdate)
{
	if (!inURL)
		return paramErr;
	CFStringRef scheme = CFURLCopyScheme(inURL);
	Boolean fileURL = scheme && CFStringCompare(scheme, CFSTR("file"), kCFCompareCaseInsensitive) == kCFCompareEqualTo;
	if (scheme)
		CFRelease(scheme);

	char path[PATH_MAX];
	if (!fileURL || !CFURLGetFileSystemRepresentation(inURL, true, (UInt8 *)path, sizeof(path)))
		return paramErr;

	xpc_connection_t connection = xpc_connection_create_mach_service("com.apple.coreservices.launchservicesd", NULL, 0);
	xpc_connection_set_event_handler(connection, ^(xpc_object_t event) {});
	xpc_connection_resume(connection);

	xpc_object_t request = xpc_dictionary_create(NULL, NULL, 0);
	xpc_dictionary_set_string(request, "register-bundle-path", path);
	xpc_dictionary_set_bool(request, "force-update", inUpdate);
	xpc_object_t reply = xpc_connection_send_message_with_reply_sync(connection, request);
	OSStatus status = kLSUnknownErr;
	if (reply) {
		if (xpc_get_type(reply) == XPC_TYPE_DICTIONARY &&
			xpc_dictionary_get_value(reply, "registration-status"))
			status = (OSStatus)xpc_dictionary_get_int64(reply, "registration-status");
		xpc_release(reply);
	}
	xpc_release(request);
	xpc_connection_cancel(connection);
	xpc_release(connection);
	return status;
}

static OSStatus launchURLHandler(CFURLRef application, CFURLRef resource)
{
	CFBundleRef bundle = CFBundleCreate(NULL, application);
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

	CFStringRef URLString = CFURLGetString(resource);
	CFIndex length = CFStringGetMaximumSizeForEncoding(CFStringGetLength(URLString), kCFStringEncodingUTF8);
	if (length < 0 || length == LONG_MAX)
		return paramErr;
	char *argument = malloc((size_t)length + 1);
	if (!argument)
		return memFullErr;

	OSStatus status = paramErr;
	if (CFStringGetCString(URLString, argument, length + 1, kCFStringEncodingUTF8)) {
		char *argv[] = {path, "-NSOpen", argument, NULL};
		status = posix_spawn(NULL, path, NULL, NULL, argv, *_NSGetEnviron()) == 0
			? noErr : kLSNoExecutableErr;
	}
	free(argument);
	return status;
}

OSStatus LSOpenFromURLSpec(const LSLaunchURLSpec *inLaunchSpec, CFURLRef *outLaunchedURL)
{
	CFStringRef scheme, extension;
	CFIndex count, i;
	CFURLRef url;
	CFRange range;
	OSStatus ret = 0, temp;

	if (outLaunchedURL)
		*outLaunchedURL = NULL;
	if (!inLaunchSpec || !inLaunchSpec->itemURLs)
		return paramErr;

	/* Inspect scheme of URL */
	count = CFArrayGetCount(inLaunchSpec->itemURLs);
	for (i = 0; i < count; i++)
	{
		url = CFArrayGetValueAtIndex(inLaunchSpec->itemURLs, i);
		scheme = CFURLCopyScheme(url);
		if (!scheme) {
			ret = paramErr;
			continue;
		}
		range = CFRangeMake(0, CFStringGetLength(scheme));

		if (CFStringCompareWithOptions(scheme, CFSTR("file"), range, kCFCompareCaseInsensitive) == kCFCompareEqualTo)
		{
			/* First check if it's a "mac thing", if not forward to xdg-open */

			/* Check for .app suffix */
			extension = CFURLCopyPathExtension(url);
			if (extension != NULL)
				range = CFRangeMake(0, CFStringGetLength(extension));
			if (extension != NULL && (CFStringCompareWithOptions(extension, CFSTR("app"), range, kCFCompareCaseInsensitive) == kCFCompareEqualTo))
			{
				temp = _LSLaunchApplication(url);
				if (temp)
					ret = temp;
			}
			else
			{
				printf("TODO: forward to xdg-open\n");
				ret = 1;
			}

			if (extension != NULL)
				CFRelease(extension);
		}
		else
		{
			CFURLRef application = inLaunchSpec->appURL
				? CFRetain(inLaunchSpec->appURL)
				: LSCopyDefaultApplicationURLForURL(url, kLSRolesAll, NULL);
			temp = application ? launchURLHandler(application, url) : kLSApplicationNotFoundErr;
			if (temp)
				ret = temp;
			else if (outLaunchedURL && !*outLaunchedURL)
				*outLaunchedURL = CFRetain(application);
			if (application)
				CFRelease(application);
		}
		CFRelease(scheme);
	}
	return ret;
}

OSStatus _LSLaunchApplication(CFURLRef appPath)
{
	CFStringRef executable, bundleName;
	CFIndex nameSize, execSize;
	CFURLRef pre, url_plus_exec;
	pid_t pid;
	char *name, *exec, *argv[2];

	/* Read info.plist, find path to main executable */
	get_main_executable_info(appPath, &executable, &bundleName);
	if (executable == NULL)
	{
		return 1;
	}
	else
	{
		url_plus_exec = CFURLCreateCopyAppendingPathComponent(kCFAllocatorDefault, appPath, CFSTR("Contents"), TRUE);
		pre = CFURLCreateCopyAppendingPathComponent(kCFAllocatorDefault, url_plus_exec, CFSTR("MacOS"), TRUE);
		CFRelease(url_plus_exec);
		url_plus_exec = CFURLCreateCopyAppendingPathComponent(kCFAllocatorDefault, pre, executable, FALSE);
		CFRelease(pre);
		/* Launch the executable */
		executable = CFURLGetString(url_plus_exec);

		/* Try to use CFBundleName first */
		if (bundleName == NULL)
			bundleName = CFStringCreateCopy(kCFAllocatorDefault, executable);
		nameSize = CFStringGetMaximumSizeOfFileSystemRepresentation(bundleName);
		name = malloc(nameSize);
		CFStringGetFileSystemRepresentation(bundleName, name, nameSize);
		execSize = CFStringGetMaximumSizeOfFileSystemRepresentation(executable);
		exec = malloc(execSize);
		CFStringGetFileSystemRepresentation(executable, exec, execSize);
		argv[0] = exec;
		argv[1] = NULL;
		pid = spawn_via_launchd(name, (const char *const *)argv, NULL);
		if (pid < 0)
		{
			printf("%s: Failed to spawn via launchd\n", exec);
			return 1;
		}
		free(name);
		free(exec);
		CFRelease(url_plus_exec);
		CFRelease(executable);

	}
	if (bundleName != NULL)
		CFRelease(bundleName);
	return 0;
}

static void get_main_executable_info(CFURLRef appURL, CFStringRef *exec, CFStringRef *bundleName)
{
	CFURLRef pre = CFURLCreateCopyAppendingPathComponent(kCFAllocatorDefault, appURL, CFSTR("Contents"), TRUE);
	CFURLRef info_plist_url = CFURLCreateCopyAppendingPathComponent(kCFAllocatorDefault, pre, CFSTR("Info.plist"), FALSE);
	CFReadStreamRef rs = CFReadStreamCreateWithFile(kCFAllocatorDefault, info_plist_url);
	CFDictionaryRef info_plist;
	CFStringRef ret = NULL;

	/* TODO: Simplify by using CFBundleGetInfoDictionary */

	*exec = NULL;
	*bundleName = NULL;

	CFRelease(pre);

	if (!CFReadStreamOpen(rs))
	{
		printf("Failed to read Info.plist\n");
		goto err_pre_info;
	}

	info_plist = CFPropertyListCreateWithStream(kCFAllocatorDefault, rs, 0, 0, NULL, NULL);

	if (CFGetTypeID(info_plist) != CFDictionaryGetTypeID())
	{
		printf("Root object of Info.plist not CFDictionaryRef!\n");
		goto err;
	}

	ret = CFDictionaryGetValue(info_plist, CFSTR("CFBundleExecutable"));
	if (ret != NULL)
		ret = CFStringCreateCopy(kCFAllocatorDefault, ret);

	*exec = ret;

	ret = CFDictionaryGetValue(info_plist, CFSTR("CFBundleName"));
	if (ret != NULL)
		*bundleName = CFStringCreateCopy(kCFAllocatorDefault, ret);

err:
	CFRelease(info_plist);
err_pre_info:
		CFRelease(rs);
	CFRelease(info_plist_url);
}

// Stub required by Electron Framework
