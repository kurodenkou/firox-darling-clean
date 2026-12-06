#include <DiskArbitration/DiskArbitration.h>
#include "DASessionInternal.h"
#include <stdlib.h>
#include <stddef.h>
#include <string.h>
#include <CoreFoundation/CFRuntime.h>
#include <CoreFoundation/CFBase.h>
#include <CoreFoundation/CFURL.h>
#include <CoreFoundation/CFDictionary.h>
#include <CoreFoundation/CoreFoundation.h>

#define CONST_STRING_DECL(name, value) const CFStringRef name = CFSTR(value);

CONST_STRING_DECL(kDADiskDescriptionVolumeKindKey, "kDADiskDescriptionVolumeKindKey");
CONST_STRING_DECL(kDADiskDescriptionVolumeMountableKey, "kDADiskDescriptionVolumeMountableKey");
CONST_STRING_DECL(kDADiskDescriptionVolumeNameKey, "kDADiskDescriptionVolumeNameKey");
CONST_STRING_DECL(kDADiskDescriptionVolumeNetworkKey, "kDADiskDescriptionVolumeNetworkKey");
CONST_STRING_DECL(kDADiskDescriptionVolumePathKey, "kDADiskDescriptionVolumePathKey");
CONST_STRING_DECL(kDADiskDescriptionVolumeUUIDKey, "kDADiskDescriptionVolumeUUIDKey");

CONST_STRING_DECL(kDADiskDescriptionMediaBlockSizeKey, "kDADiskDescriptionMediaBlockSizeKey");
CONST_STRING_DECL(kDADiskDescriptionMediaBSDMajorKey, "kDADiskDescriptionMediaBSDMajorKey");
CONST_STRING_DECL(kDADiskDescriptionMediaBSDMinorKey, "kDADiskDescriptionMediaBSDMinorKey");
CONST_STRING_DECL(kDADiskDescriptionMediaBSDNameKey, "kDADiskDescriptionMediaBSDNameKey");
CONST_STRING_DECL(kDADiskDescriptionMediaBSDUnitKey, "kDADiskDescriptionMediaBSDUnitKey");
CONST_STRING_DECL(kDADiskDescriptionMediaContentKey, "kDADiskDescriptionMediaContentKey");
CONST_STRING_DECL(kDADiskDescriptionMediaEjectableKey, "kDADiskDescriptionMediaEjectableKey");
CONST_STRING_DECL(kDADiskDescriptionMediaIconKey, "kDADiskDescriptionMediaIconKey");
CONST_STRING_DECL(kDADiskDescriptionMediaKindKey, "kDADiskDescriptionMediaKindKey");
CONST_STRING_DECL(kDADiskDescriptionMediaLeafKey, "kDADiskDescriptionMediaLeafKey");
CONST_STRING_DECL(kDADiskDescriptionMediaNameKey, "kDADiskDescriptionMediaNameKey");
CONST_STRING_DECL(kDADiskDescriptionMediaPathKey, "kDADiskDescriptionMediaPathKey");
CONST_STRING_DECL(kDADiskDescriptionMediaRemovableKey, "kDADiskDescriptionMediaRemovableKey");
CONST_STRING_DECL(kDADiskDescriptionMediaSizeKey, "kDADiskDescriptionMediaSizeKey");
CONST_STRING_DECL(kDADiskDescriptionMediaTypeKey, "kDADiskDescriptionMediaTypeKey");
CONST_STRING_DECL(kDADiskDescriptionMediaUUIDKey, "kDADiskDescriptionMediaUUIDKey");
CONST_STRING_DECL(kDADiskDescriptionMediaWholeKey, "kDADiskDescriptionMediaWholeKey");
CONST_STRING_DECL(kDADiskDescriptionMediaWritableKey, "kDADiskDescriptionMediaWritableKey");
CONST_STRING_DECL(kDADiskDescriptionMediaEncryptedKey, "kDADiskDescriptionMediaEncryptedKey");
CONST_STRING_DECL(kDADiskDescriptionMediaEncryptionDetailKey, "kDADiskDescriptionMediaEncryptionDetailKey");

CONST_STRING_DECL(kDADiskDescriptionDeviceGUIDKey, "kDADiskDescriptionDeviceGUIDKey");
CONST_STRING_DECL(kDADiskDescriptionDeviceInternalKey, "kDADiskDescriptionDeviceInternalKey");
CONST_STRING_DECL(kDADiskDescriptionDeviceModelKey, "kDADiskDescriptionDeviceModelKey");
CONST_STRING_DECL(kDADiskDescriptionDevicePathKey, "kDADiskDescriptionDevicePathKey");
CONST_STRING_DECL(kDADiskDescriptionDeviceProtocolKey, "kDADiskDescriptionDeviceProtocolKey");
CONST_STRING_DECL(kDADiskDescriptionDeviceRevisionKey, "kDADiskDescriptionDeviceRevisionKey");                                                                                                                                              
CONST_STRING_DECL(kDADiskDescriptionDeviceUnitKey, "kDADiskDescriptionDeviceUnitKey");                                                                                                                                                      
CONST_STRING_DECL(kDADiskDescriptionDeviceVendorKey, "kDADiskDescriptionDeviceVendorKey");                                                                                                                                                  
CONST_STRING_DECL(kDADiskDescriptionDeviceTDMLockedKey, "kDADiskDescriptionDeviceTDMLockedKey");

CONST_STRING_DECL(kDADiskDescriptionBusNameKey, "kDADiskDescriptionBusNameKey");                                                                                                                                                            
CONST_STRING_DECL(kDADiskDescriptionBusPathKey, "kDADiskDescriptionBusPathKey");                                                                                                                                                            

struct __DADisk
{
  CFRuntimeBase _parent;
  DASessionRef session;
  CFStringRef path;
  DADiskOptions options;
  Boolean claimed;
};

static CFTypeID _kDADiskTypeID = 0;
static void DADiskFinalize(CFTypeRef cf);
static Boolean DADiskEqual(CFTypeRef cf1, CFTypeRef cf2);
static CFHashCode DADiskHash(CFTypeRef cf);
static DADiskRef DADiskCreateCopy (CFAllocatorRef allocator, DADiskRef disk);

static CFRuntimeClass DADiskClass = {
  0,
  "DADisk",
  NULL,
  (CFTypeRef (*)(CFAllocatorRef, CFTypeRef)) DADiskCreateCopy,
  DADiskFinalize,
  DADiskEqual,
  DADiskHash,
  NULL,
  NULL
};

__attribute__((constructor))
void
DADiskInitialize (void)
{
	_kDADiskTypeID = _CFRuntimeRegisterClass (&DADiskClass);
}

#define DADISK_SIZE sizeof(struct __DADisk) - sizeof(CFRuntimeBase)

static void
DADiskFinalize (CFTypeRef cf)
{
	DADiskRef disk = (DADiskRef) cf;
	CFRelease(disk->session);
	CFRelease(disk->path);
}

static Boolean
DADiskEqual (CFTypeRef cf1, CFTypeRef cf2)
{
	DADiskRef d1 = (DADiskRef) cf1;
	DADiskRef d2 = (DADiskRef) cf2;
	return CFStringCompare(d1->path, d2->path, 0) == kCFCompareEqualTo;
}

static CFHashCode
DADiskHash (CFTypeRef cf)
{
	return CFHash(((DADiskRef) cf)->path);
}

static DADiskRef
DADiskCreateCopy (CFAllocatorRef allocator, DADiskRef disk)
{
	CFStringRef path;
	DADiskRef new;
	
	new = (DADiskRef) _CFRuntimeCreateInstance (allocator, _kDADiskTypeID,
												DADISK_SIZE, 0);
	new->path = (CFStringRef) CFRetain(disk->path);
	new->session = (DASessionRef) CFRetain(disk->session);
	new->options = disk->options;
	
	return new;
}

CFTypeID DADiskGetTypeID(void)
{
	return _kDADiskTypeID;
}

DADiskRef DADiskCreateFromBSDName(CFAllocatorRef allocator,
		DASessionRef session, const char* name)
{
	CFStringRef path;
	DADiskRef new;
	
	path = CFStringCreateWithCString(allocator, name, kCFStringEncodingUTF8);
	
	new = (DADiskRef) _CFRuntimeCreateInstance (allocator, _kDADiskTypeID,
												DADISK_SIZE, 0);
	new->path = path;
	new->session = (DASessionRef) CFRetain(session);
	
	return new;
}

DADiskRef DADiskCreateFromIOMedia(CFAllocatorRef allocator,
		DASessionRef session, io_service_t media)
{
	return DADiskCreateFromBSDName(allocator, session, "/dummy");
}

DADiskRef DADiskCreateFromVolumePath(CFAllocatorRef allocator,
		DASessionRef session, CFURLRef url)
{
	CFStringRef path;
	DADiskRef new;
	
	new = (DADiskRef) _CFRuntimeCreateInstance (allocator, _kDADiskTypeID,
												DADISK_SIZE, 0);
	new->path = (CFStringRef) CFRetain(CFURLGetString(url));
	new->session = (DASessionRef) CFRetain(session);
	
	return new;
}

const char* DADiskGetBSDName(DADiskRef disk)
{
	return CFStringGetCStringPtr(disk->path,kCFStringEncodingUTF8);
}

io_service_t DADiskCopyIOMedia(DADiskRef disk)
{
	return 0;
}

CFDictionaryRef DADiskCopyDescription(DADiskRef disk)
{
	return CFDictionaryCreate(NULL, NULL, NULL, 0,
			&kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
}

DADiskRef DADiskCopyWholeDisk(DADiskRef disk)
{
	return (DADiskRef) CFRetain(disk);
}

// Disk operations. Darling has no disk arbitration daemon to mount, unmount,
// rename or eject anything, so each operation completes, as on macOS, by
// calling its callback on the session's run loop or dispatch queue, with a
// kDAReturnUnsupported dissenter. Claims are kept per disk object.

typedef void (*_DADiskResultCallback)(DADiskRef disk, DADissenterRef dissenter, void *context);

typedef struct {
	_DADiskResultCallback callback;
	DADiskRef disk;
	DADissenterRef dissenter;
	void *context;
} _DADiskResult;

static void deliverResult(void *info)
{
	_DADiskResult *result = info;
	result->callback(result->disk, result->dissenter, result->context);
	CFRelease(result->disk);
	if (result->dissenter != NULL)
		CFRelease(result->dissenter);
	free(result);
}

static void complete(DADiskRef disk, DAReturn status, void *callback, void *context)
{
	if (callback == NULL)
		return;

	_DADiskResult *result = malloc(sizeof(*result));
	if (result == NULL)
		return;
	result->callback = (_DADiskResultCallback) callback;
	result->disk = (DADiskRef) CFRetain(disk);
	result->dissenter = status == kDAReturnSuccess ? NULL
		: DADissenterCreate(kCFAllocatorDefault, status, NULL);
	result->context = context;

	if (!_DASessionDeliver(disk->session, deliverResult, result)) {
		// Not scheduled: macOS never calls back.
		CFRelease(result->disk);
		if (result->dissenter != NULL)
			CFRelease(result->dissenter);
		free(result);
	}
}

void DADiskMount(DADiskRef disk, CFURLRef path, DADiskMountOptions options,
		DADiskMountCallback callback, void *context)
{
	complete(disk, kDAReturnUnsupported, callback, context);
}

void DADiskMountWithArguments(DADiskRef disk, CFURLRef path, DADiskMountOptions options,
		DADiskMountCallback callback, void *context, CFStringRef arguments[])
{
	complete(disk, kDAReturnUnsupported, callback, context);
}

void DADiskRename(DADiskRef disk, CFStringRef name, DADiskRenameOptions options,
		DADiskRenameCallback callback, void *context)
{
	complete(disk, kDAReturnUnsupported, callback, context);
}

void DADiskUnmount(DADiskRef disk, DADiskUnmountOptions options,
		DADiskUnmountCallback callback, void *context)
{
	complete(disk, kDAReturnUnsupported, callback, context);
}

void DADiskEject(DADiskRef disk, DADiskEjectOptions options,
		DADiskEjectCallback callback, void *context)
{
	complete(disk, kDAReturnUnsupported, callback, context);
}

void DADiskClaim(DADiskRef disk, DADiskClaimOptions options,
		DADiskClaimReleaseCallback release, void *releaseContext,
		DADiskClaimCallback callback, void *callbackContext)
{
	// Nothing else can hold or ask for a claim, so a claim always succeeds
	// and its release callback is never called.
	disk->claimed = TRUE;
	complete(disk, kDAReturnSuccess, callback, callbackContext);
}

Boolean DADiskIsClaimed(DADiskRef disk)
{
	return disk->claimed;
}

void DADiskUnclaim(DADiskRef disk)
{
	disk->claimed = FALSE;
}

DADiskOptions DADiskGetOptions(DADiskRef disk)
{
	return disk->options;
}

DAReturn DADiskSetOptions(DADiskRef disk, DADiskOptions options, Boolean value)
{
	if (value)
		disk->options |= options;
	else
		disk->options &= ~options;
	return kDAReturnSuccess;
}
