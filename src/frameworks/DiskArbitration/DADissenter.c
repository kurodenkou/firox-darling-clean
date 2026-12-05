#include "DADissenter.h"
#include <CoreFoundation/CFRuntime.h>

struct _DADissenter
{
  CFRuntimeBase _parent;
  DAReturn status;
  CFStringRef string;
};

static CFTypeID _kDADissenterTypeID = 0;
static void DADissenterFinalize(CFTypeRef cf);
static Boolean DADissenterEqual(CFTypeRef cf1, CFTypeRef cf2);
static CFHashCode DADissenterHash(CFTypeRef cf);
static DADissenterRef DADissenterCreateCopy (CFAllocatorRef allocator, DADissenterRef disk);

static CFRuntimeClass DADissenterClass = {
  0,
  "DADissenter",
  NULL,
  (CFTypeRef (*)(CFAllocatorRef, CFTypeRef)) DADissenterCreateCopy,
  DADissenterFinalize,
  DADissenterEqual,
  DADissenterHash,
  NULL,
  NULL
};

__attribute__((constructor))
void
DADissenterInitialize (void)
{
	_kDADissenterTypeID = _CFRuntimeRegisterClass (&DADissenterClass);
}

#define DADISSENTER_SIZE sizeof(struct _DADissenter) - sizeof(CFRuntimeBase)

static void
DADissenterFinalize (CFTypeRef cf)
{
	struct _DADissenter *dissenter = (struct _DADissenter *) cf;
	if (dissenter->string != NULL)
		CFRelease(dissenter->string);
}

static Boolean
DADissenterEqual (CFTypeRef cf1, CFTypeRef cf2)
{
	return cf1 == cf2;
}

static CFHashCode
DADissenterHash (CFTypeRef cf)
{
	return (CFHashCode) cf;
}

static DADissenterRef
DADissenterCreateCopy (CFAllocatorRef allocator, DADissenterRef disk)
{
	return (DADissenterRef) CFRetain(disk);
}

CFTypeID DADissenterGetTypeID(void)
{
	return _kDADissenterTypeID;
}

DADissenterRef DADissenterCreate(CFAllocatorRef allocator, DAReturn status, CFStringRef string)
{
	struct _DADissenter *new;
	
	new = (struct _DADissenter *) _CFRuntimeCreateInstance (allocator,
												_kDADissenterTypeID,
												DADISSENTER_SIZE, 0);
	if (new == NULL)
		return NULL;
	new->status = status;
	new->string = string ? CFStringCreateCopy(allocator, string) : NULL;
	
	return (DADissenterRef) new;
}

DAReturn DADissenterGetStatus(DADissenterRef dissenter)
{
	return ((struct _DADissenter *) dissenter)->status;
}

CFStringRef DADissenterGetStatusString(DADissenterRef dissenter)
{
	return ((struct _DADissenter *) dissenter)->string;
}
