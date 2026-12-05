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

// Sessions keep where they are scheduled and what callbacks they have
// registered, with macOS's registration semantics. Darling has no disk
// arbitration daemon, so no disks appear, change or disappear and no
// approval is ever asked for: registered callbacks are kept (and removed by
// DAUnregisterCallback) but not called. See DADisk.c for disk operations.

#include "DASessionInternal.h"
#include "DASession.h"
#include <dispatch/dispatch.h>
#include <pthread.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <CoreFoundation/CFRuntime.h>
#include <CoreFoundation/CoreFoundation.h>

typedef struct _DACallbackRecord {
	struct _DACallbackRecord *next;
	_DACallbackKind kind;
	void *callback;
	void *context;
	CFDictionaryRef match;
	CFArrayRef watch;
	CFIndex order;
} _DACallbackRecord;

// DASession and DAApprovalSession objects.
struct _DASession
{
	CFRuntimeBase _parent;
	pthread_mutex_t lock;
	_DACallbackRecord *callbacks;
	CFRunLoopRef runLoop;
	CFMutableArrayRef runLoopModes;
	dispatch_queue_t queue;
};

#define DASESSION_SIZE (sizeof(struct _DASession) - sizeof(CFRuntimeBase))

static void DASessionFinalize(CFTypeRef cf);

static CFTypeID _kDASessionTypeID = 0;
static CFTypeID _kDAApprovalSessionTypeID = 0;

static CFRuntimeClass DASessionClass = {
	0, "DASession", NULL, NULL, DASessionFinalize, NULL, NULL, NULL, NULL
};

static CFRuntimeClass DAApprovalSessionClass = {
	0, "DAApprovalSession", NULL, NULL, DASessionFinalize, NULL, NULL, NULL, NULL
};

__attribute__((constructor))
static void DASessionInitialize(void)
{
	_kDASessionTypeID = _CFRuntimeRegisterClass(&DASessionClass);
	_kDAApprovalSessionTypeID = _CFRuntimeRegisterClass(&DAApprovalSessionClass);
}

static struct _DASession *sessionData(const void *session)
{
	return (struct _DASession *) session;
}

static void freeRecord(_DACallbackRecord *record)
{
	if (record->match != NULL)
		CFRelease(record->match);
	if (record->watch != NULL)
		CFRelease(record->watch);
	free(record);
}

static void DASessionFinalize(CFTypeRef cf)
{
	struct _DASession *session = sessionData(cf);

	while (session->callbacks != NULL) {
		_DACallbackRecord *next = session->callbacks->next;
		freeRecord(session->callbacks);
		session->callbacks = next;
	}
	if (session->runLoop != NULL)
		CFRelease(session->runLoop);
	if (session->runLoopModes != NULL)
		CFRelease(session->runLoopModes);
	if (session->queue != NULL)
		dispatch_release(session->queue);
	pthread_mutex_destroy(&session->lock);
}

static void *createSession(CFAllocatorRef allocator, CFTypeID type)
{
	struct _DASession *session = (struct _DASession *)
			_CFRuntimeCreateInstance(allocator, type, DASESSION_SIZE, NULL);
	if (session == NULL)
		return NULL;

	pthread_mutex_init(&session->lock, NULL);
	session->runLoopModes = CFArrayCreateMutable(allocator, 0, &kCFTypeArrayCallBacks);
	return session;
}

CFTypeID DASessionGetTypeID(void)
{
	return _kDASessionTypeID;
}

CFTypeID DAApprovalSessionGetTypeID(void)
{
	return _kDAApprovalSessionTypeID;
}

DASessionRef DASessionCreate(CFAllocatorRef allocator)
{
	return (DASessionRef) createSession(allocator, _kDASessionTypeID);
}

DAApprovalSessionRef DAApprovalSessionCreate(CFAllocatorRef allocator)
{
	return (DAApprovalSessionRef) createSession(allocator, _kDAApprovalSessionTypeID);
}

// Scheduling

static void scheduleWithRunLoop(void *sessionRef, CFRunLoopRef runLoop, CFStringRef mode)
{
	struct _DASession *session = sessionData(sessionRef);
	if (runLoop == NULL || mode == NULL)
		return;

	pthread_mutex_lock(&session->lock);
	if (session->runLoop != runLoop) {
		// A session is scheduled on one run loop at a time.
		if (session->runLoop != NULL)
			CFRelease(session->runLoop);
		session->runLoop = (CFRunLoopRef) CFRetain(runLoop);
		CFArrayRemoveAllValues(session->runLoopModes);
	}
	if (!CFArrayContainsValue(session->runLoopModes,
			CFRangeMake(0, CFArrayGetCount(session->runLoopModes)), mode))
		CFArrayAppendValue(session->runLoopModes, mode);
	pthread_mutex_unlock(&session->lock);
}

static void unscheduleFromRunLoop(void *sessionRef, CFRunLoopRef runLoop, CFStringRef mode)
{
	struct _DASession *session = sessionData(sessionRef);

	pthread_mutex_lock(&session->lock);
	if (session->runLoop == runLoop && mode != NULL) {
		CFIndex count = CFArrayGetCount(session->runLoopModes);
		CFIndex index = CFArrayGetFirstIndexOfValue(session->runLoopModes, CFRangeMake(0, count), mode);
		if (index != kCFNotFound)
			CFArrayRemoveValueAtIndex(session->runLoopModes, index);
		if (CFArrayGetCount(session->runLoopModes) == 0) {
			CFRelease(session->runLoop);
			session->runLoop = NULL;
		}
	}
	pthread_mutex_unlock(&session->lock);
}

void DASessionScheduleWithRunLoop(DASessionRef session,
		CFRunLoopRef runLoop, CFStringRef runLoopMode)
{
	scheduleWithRunLoop(session, runLoop, runLoopMode);
}

void DASessionUnscheduleFromRunLoop(DASessionRef session,
		CFRunLoopRef runLoop, CFStringRef runLoopMode)
{
	unscheduleFromRunLoop(session, runLoop, runLoopMode);
}

void DAApprovalSessionScheduleWithRunLoop(DAApprovalSessionRef session,
		CFRunLoopRef runLoop, CFStringRef runLoopMode)
{
	scheduleWithRunLoop(session, runLoop, runLoopMode);
}

void DAApprovalSessionUnscheduleFromRunLoop(DAApprovalSessionRef session,
		CFRunLoopRef runLoop, CFStringRef runLoopMode)
{
	unscheduleFromRunLoop(session, runLoop, runLoopMode);
}

void DASessionSetDispatchQueue(DASessionRef sessionRef, dispatch_queue_t queue)
{
	struct _DASession *session = sessionData(sessionRef);

	if (queue != NULL)
		dispatch_retain(queue);
	pthread_mutex_lock(&session->lock);
	dispatch_queue_t old = session->queue;
	session->queue = queue;
	pthread_mutex_unlock(&session->lock);
	if (old != NULL)
		dispatch_release(old);
}

// Delivery

typedef struct {
	void (*function)(void *);
	void *info;
} _DADelivery;

static void deliverFromTimer(CFRunLoopTimerRef timer, void *info)
{
	_DADelivery *delivery = info;
	delivery->function(delivery->info);
	CFRunLoopTimerInvalidate(timer);
}

static void releaseDelivery(const void *info)
{
	free((void *) info);
}

bool _DASessionDeliver(DASessionRef sessionRef, void (*function)(void *info), void *info)
{
	struct _DASession *session = sessionData(sessionRef);
	bool delivered = false;

	pthread_mutex_lock(&session->lock);
	if (session->queue != NULL) {
		dispatch_async_f(session->queue, info, function);
		delivered = true;
	} else if (session->runLoop != NULL) {
		_DADelivery *delivery = malloc(sizeof(*delivery));
		if (delivery != NULL) {
			delivery->function = function;
			delivery->info = info;

			CFRunLoopTimerContext context = { 0, delivery, NULL, releaseDelivery, NULL };
			CFRunLoopTimerRef timer = CFRunLoopTimerCreate(kCFAllocatorDefault,
					CFAbsoluteTimeGetCurrent(), 0, 0, 0, deliverFromTimer, &context);
			for (CFIndex i = 0; i < CFArrayGetCount(session->runLoopModes); i++)
				CFRunLoopAddTimer(session->runLoop, timer,
						(CFStringRef) CFArrayGetValueAtIndex(session->runLoopModes, i));
			CFRunLoopWakeUp(session->runLoop);
			CFRelease(timer);
			delivered = true;
		}
	}
	pthread_mutex_unlock(&session->lock);
	return delivered;
}

// Callback registration

void _DASessionRegisterCallback(DASessionRef sessionRef, _DACallbackKind kind,
		CFDictionaryRef match, CFArrayRef watch, CFIndex order,
		void *callback, void *context)
{
	struct _DASession *session = sessionData(sessionRef);
	if (session == NULL || callback == NULL)
		return;

	_DACallbackRecord *record = calloc(1, sizeof(*record));
	if (record == NULL)
		return;
	record->kind = kind;
	record->callback = callback;
	record->context = context;
	record->match = match ? CFDictionaryCreateCopy(kCFAllocatorDefault, match) : NULL;
	record->watch = watch ? CFArrayCreateCopy(kCFAllocatorDefault, watch) : NULL;
	record->order = order;

	pthread_mutex_lock(&session->lock);
	_DACallbackRecord **tail = &session->callbacks;
	while (*tail != NULL)
		tail = &(*tail)->next;
	*tail = record;
	pthread_mutex_unlock(&session->lock);
}

static bool isApproval(_DACallbackKind kind)
{
	return kind == _kDACallbackDiskMountApproval ||
		kind == _kDACallbackDiskUnmountApproval ||
		kind == _kDACallbackDiskEjectApproval;
}

// Removes every registration of callback with context, of approval
// callbacks or of the others.
static void unregisterCallback(DASessionRef sessionRef, void *callback, void *context, bool approval)
{
	struct _DASession *session = sessionData(sessionRef);
	if (session == NULL || callback == NULL)
		return;

	pthread_mutex_lock(&session->lock);
	_DACallbackRecord **link = &session->callbacks;
	while (*link != NULL) {
		_DACallbackRecord *record = *link;
		if (record->callback == callback && isApproval(record->kind) == approval &&
			record->context == context) {
			*link = record->next;
			freeRecord(record);
		} else {
			link = &record->next;
		}
	}
	pthread_mutex_unlock(&session->lock);
}

void DARegisterDiskAppearedCallback(DASessionRef session, CFDictionaryRef match,
		DADiskAppearedCallback callback, void *context)
{
	_DASessionRegisterCallback(session, _kDACallbackDiskAppeared, match, NULL, 0, callback, context);
}

void DARegisterDiskDescriptionChangedCallback(DASessionRef session, CFDictionaryRef match,
		CFArrayRef watch, DADiskDescriptionChangedCallback callback, void *context)
{
	_DASessionRegisterCallback(session, _kDACallbackDiskDescriptionChanged, match, watch, 0, callback, context);
}

void DARegisterDiskDisappearedCallback(DASessionRef session, CFDictionaryRef match,
		DADiskDisappearedCallback callback, void *context)
{
	_DASessionRegisterCallback(session, _kDACallbackDiskDisappeared, match, NULL, 0, callback, context);
}

void DARegisterDiskPeekCallback(DASessionRef session, CFDictionaryRef match,
		CFIndex order, DADiskPeekCallback callback, void *context)
{
	_DASessionRegisterCallback(session, _kDACallbackDiskPeek, match, NULL, order, callback, context);
}

void DARegisterDiskMountApprovalCallback(DASessionRef session, CFDictionaryRef match,
		DADiskMountApprovalCallback callback, void *context)
{
	_DASessionRegisterCallback(session, _kDACallbackDiskMountApproval, match, NULL, 0, callback, context);
}

void DARegisterDiskUnmountApprovalCallback(DASessionRef session, CFDictionaryRef match,
		DADiskUnmountApprovalCallback callback, void *context)
{
	_DASessionRegisterCallback(session, _kDACallbackDiskUnmountApproval, match, NULL, 0, callback, context);
}

void DARegisterDiskEjectApprovalCallback(DASessionRef session, CFDictionaryRef match,
		DADiskEjectApprovalCallback callback, void *context)
{
	_DASessionRegisterCallback(session, _kDACallbackDiskEjectApproval, match, NULL, 0, callback, context);
}

void DAUnregisterCallback(DASessionRef session, void *callback, void *context)
{
	unregisterCallback(session, callback, context, false);
	// DAUnregisterCallback also removes approval callbacks, as on macOS.
	unregisterCallback(session, callback, context, true);
}

void DAUnregisterApprovalCallback(DASessionRef session, void *callback, void *context)
{
	unregisterCallback(session, callback, context, true);
}
