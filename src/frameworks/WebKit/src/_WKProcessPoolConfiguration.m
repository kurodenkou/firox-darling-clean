/*
 This file is part of Darling.

 Copyright (C) 2017 Lubos Dolezel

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

#import <WebKit/_WKProcessPoolConfiguration.h>

@implementation _WKProcessPoolConfiguration

@synthesize shouldCaptureAudioInUIProcess = _shouldCaptureAudioInUIProcess;
@synthesize processSwapsOnNavigation = _processSwapsOnNavigation;
@synthesize alwaysKeepAndReuseSwappedProcesses = _alwaysKeepAndReuseSwappedProcesses;
@synthesize prewarmsProcessesAutomatically = _prewarmsProcessesAutomatically;
@synthesize injectedBundleURL = _injectedBundleURL;

- (id)copyWithZone:(NSZone *)zone
{
    _WKProcessPoolConfiguration *copy = [[[self class] allocWithZone:zone] init];
    copy.shouldCaptureAudioInUIProcess = self.shouldCaptureAudioInUIProcess;
    copy.processSwapsOnNavigation = self.processSwapsOnNavigation;
    copy.alwaysKeepAndReuseSwappedProcesses = self.alwaysKeepAndReuseSwappedProcesses;
    copy.prewarmsProcessesAutomatically = self.prewarmsProcessesAutomatically;
    copy.injectedBundleURL = self.injectedBundleURL;
    return copy;
}

- (void)dealloc
{
    [_injectedBundleURL release];
    [super dealloc];
}

- (NSMethodSignature *)methodSignatureForSelector:(SEL)aSelector {
    return [NSMethodSignature signatureWithObjCTypes: "v@:"];
}

- (void)forwardInvocation:(NSInvocation *)anInvocation {
    NSLog(@"Stub called: %@ in %@", NSStringFromSelector([anInvocation selector]), [self class]);
}

@end
