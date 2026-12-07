#ifndef DARLING_FINDERSYNC_H
#define DARLING_FINDERSYNC_H

#import <Foundation/NSExtensionContext.h>

@interface FIFinderSyncController : NSExtensionContext
+ (BOOL)isExtensionEnabled;
+ (void)showExtensionManagementInterface;
@end

#endif
