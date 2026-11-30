#include <CoreVideo/CVDisplayLink.h>
#include <memory>
#import <AppKit/NSApplication.h>
#import <AppKit/NSWindow.h>
#import <AppKit/NSScreen.h>
#import <Foundation/Foundation.h>
#include <dispatch/dispatch.h>
#include <mach/mach_time.h>
#include <CoreGraphics/CGWindow.h>
#include <CoreGraphics/CGDirectDisplay.h>

@interface DarlingDisplayLink : NSObject {
@public
	CGDirectDisplayID display;
	CVDisplayLinkOutputCallback callback;
	void *callbackContext;
	dispatch_source_t timer;
	unsigned owners;
}
@end

@implementation DarlingDisplayLink
- (instancetype)init
{
	self = [super init];
	if (self)
		owners = 1;
	return self;
}
@end

CVReturn CVDisplayLinkCreateWithActiveCGDisplays(CVDisplayLinkRef* displayLinkOut)
{
	uint32_t displayCount;
	std::unique_ptr<CGDirectDisplayID[]> displays;

	CGError err = CGGetActiveDisplayList(0, nullptr, &displayCount);
	if (err != kCGErrorSuccess)
		return err;

	displays.reset(new CGDirectDisplayID[displayCount]);

	err = CGGetActiveDisplayList(displayCount, displays.get(), &displayCount);
	if (err != kCGErrorSuccess)
		return err;
	
	if (!displayCount)
		return kCVReturnInvalidDisplay;
	return CVDisplayLinkCreateWithCGDisplay(displays[0], displayLinkOut);
}

CVReturn CVDisplayLinkStart(CVDisplayLinkRef displayLink)
{
	DarlingDisplayLink *link = (DarlingDisplayLink *)displayLink;
	if (!link)
		return kCVReturnInvalidArgument;

	@synchronized (link) {
		if (link->timer)
			return kCVReturnDisplayLinkAlreadyRunning;
		if (!link->callback)
			return kCVReturnDisplayLinkCallbacksNotSet;

		CVTime period = CVDisplayLinkGetNominalOutputVideoRefreshPeriod(displayLink);
		int32_t rate = period.timeScale > 0 ? period.timeScale : 60;
		uint64_t interval = NSEC_PER_SEC / rate;
		mach_timebase_info_data_t timebase;
		mach_timebase_info(&timebase);
		uint64_t hostInterval = interval * timebase.denom / timebase.numer;
		dispatch_source_t source = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0,
			dispatch_get_global_queue(DISPATCH_QUEUE_PRIORITY_HIGH, 0));
		if (!source)
			return kCVReturnAllocationFailed;
		link->timer = source;
		dispatch_source_set_timer(source, dispatch_time(DISPATCH_TIME_NOW, interval), interval, interval / 10);
		dispatch_source_set_event_handler(source, ^{
			@autoreleasepool {
				@synchronized (link) {
					if (link->timer != source || !link->callback)
						return;

					CVTimeStamp now = {};
					now.hostTime = mach_absolute_time();
					now.videoTimeScale = rate;
					now.videoRefreshPeriod = 1;
					now.rateScalar = 1;
					now.flags = kCVTimeStampHostTimeValid |
						kCVTimeStampVideoRefreshPeriodValid | kCVTimeStampRateScalarValid;
					CVTimeStamp output = now;
					output.hostTime += hostInterval;
					CVOptionFlags flags = 0;
					link->callback(displayLink, &now, &output, 0, &flags, link->callbackContext);
				}
			}
		});
		dispatch_resume(source);
	}
	return kCVReturnSuccess;
}

CVReturn CVDisplayLinkStop(CVDisplayLinkRef displayLink)
{
	DarlingDisplayLink *link = (DarlingDisplayLink *)displayLink;
	if (!link)
		return kCVReturnInvalidArgument;

	@synchronized (link) {
		dispatch_source_t timer = link->timer;
		if (!timer)
			return kCVReturnDisplayLinkNotRunning;
		link->timer = nullptr;
		dispatch_source_cancel(timer);
		dispatch_release(timer);
	}
	return kCVReturnSuccess;
}

Boolean CVDisplayLinkIsRunning(CVDisplayLinkRef displayLink)
{
	DarlingDisplayLink *link = (DarlingDisplayLink *)displayLink;
	if (!link)
		return false;
	@synchronized (link) {
		return link->timer != nullptr;
	}
}

CVDisplayLinkRef CVDisplayLinkRetain(CVDisplayLinkRef displayLink)
{
	DarlingDisplayLink *link = (DarlingDisplayLink *)displayLink;
	if (link) {
		@synchronized (link) {
			++link->owners;
			[link retain];
		}
	}
	return displayLink;
}

void CVDisplayLinkRelease(CVDisplayLinkRef displayLink)
{
	DarlingDisplayLink *link = (DarlingDisplayLink *)displayLink;
	if (link) {
		@synchronized (link) {
			if (--link->owners == 0)
				CVDisplayLinkStop(displayLink);
		}
		[link release];
	}
}

CVReturn CVDisplayLinkSetOutputCallback(CVDisplayLinkRef displayLink, CVDisplayLinkOutputCallback callback, void *userInfo)
{
	DarlingDisplayLink *link = (DarlingDisplayLink *)displayLink;
	if (!link)
		return kCVReturnInvalidArgument;

	@synchronized (link) {
		link->callback = callback;
		link->callbackContext = userInfo;
	}
	return kCVReturnSuccess;
}

CVReturn CVDisplayLinkSetCurrentCGDisplay(CVDisplayLinkRef displayLink, CGDirectDisplayID displayID)
{
	DarlingDisplayLink *link = (DarlingDisplayLink *)displayLink;
	if (!link)
		return kCVReturnInvalidArgument;
	if (displayID == kCGNullDirectDisplay)
		return kCVReturnInvalidDisplay;

	@synchronized (link) {
		link->display = displayID;
	}
	return kCVReturnSuccess;
}

CVReturn CVDisplayLinkSetCurrentCGDisplayFromOpenGLContext(CVDisplayLinkRef displayLink, CGLContextObj cglContext, CGLPixelFormatObj cglPixelFormat)
{
	if (!displayLink)
		return kCVReturnInvalidArgument;

	NSArray *windowArray = [[NSClassFromString(@"NSApplication") sharedApplication] windows];
	if (!windowArray)
		return kCVReturnError;

	for (NSWindow* window in windowArray)
	{
		CGWindow* cgw = [window platformWindow];
		CGLContextObj ctxt = [cgw cglContext];
		if (ctxt == cglContext)
		{
			CGDirectDisplayID displayID = [window.screen cgDirectDisplayID];
			return CVDisplayLinkSetCurrentCGDisplay(displayLink, displayID);
		}
	}
	
	return kCVReturnError;
}

CGDirectDisplayID CVDisplayLinkGetCurrentCGDisplay( CVDisplayLinkRef CV_NONNULL displayLink )
{
	DarlingDisplayLink *link = (DarlingDisplayLink *)displayLink;
	if (!link)
		return kCGNullDirectDisplay;
	@synchronized (link) {
		return link->display;
	}
}

CVReturn CVDisplayLinkCreateWithCGDisplay(
    CGDirectDisplayID displayID,
    CV_RETURNS_RETAINED_PARAMETER CVDisplayLinkRef CV_NULLABLE * CV_NONNULL displayLinkOut )
{
	if (!displayLinkOut)
		return kCVReturnInvalidArgument;
	if (displayID == kCGNullDirectDisplay)
		return kCVReturnInvalidDisplay;
	DarlingDisplayLink *link = [[DarlingDisplayLink alloc] init];
	if (!link)
		return kCVReturnAllocationFailed;
	link->display = displayID;
	*displayLinkOut = (CVDisplayLinkRef)link;
	return kCVReturnSuccess;
}

CVTime CVDisplayLinkGetNominalOutputVideoRefreshPeriod( CVDisplayLinkRef CV_NONNULL displayLink )
{
	CVTime time = { 0, 0, kCVTimeIsIndefinite };
	CGDirectDisplayID displayId = CVDisplayLinkGetCurrentCGDisplay(displayLink);
	if (displayId == kCGNullDirectDisplay)
		return time;

	CGDisplayModeRef mode = CGDisplayCopyDisplayMode(displayId);
	if (!mode)
		return time;

	double rate = CGDisplayModeGetRefreshRate(mode);
	if (rate < 1.0)
		rate = 60.0;

	time.flags = 0;
	time.timeValue = 1.0;
	time.timeScale = rate;

	CGDisplayModeRelease(mode);
	return time;
}
