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

#import <WebKit/WKWebsiteDataStore.h>

#import <WebKit/WKWebView.h>

#ifdef DARLING_WEBKIT_APPKIT
@interface WKWebView (DarlingSubresourceDomains)
- (void)_getLoadedSubresourceDomains:(void (^)(NSArray<NSString *> *))completion;
- (void)_clearLoadedSubresourceDomains;
@end
#endif
@implementation WKWebsiteDataStore

- (void)_loadedSubresourceDomainsFor:(WKWebView *)view
    completionHandler:(void (^)(NSArray<NSString *> *))completion
{
    if (!completion)
        return;
#ifdef DARLING_WEBKIT_APPKIT
    if (view) {
        [view _getLoadedSubresourceDomains:completion];
        return;
    }
#endif
    completion(nil);
}

- (void)_clearLoadedSubresourceDomainsFor:(WKWebView *)view
{
#ifdef DARLING_WEBKIT_APPKIT
    [view _clearLoadedSubresourceDomains];
#endif
}

- (NSMethodSignature *)methodSignatureForSelector:(SEL)aSelector {
    return [NSMethodSignature signatureWithObjCTypes: "v@:"];
}

- (void)forwardInvocation:(NSInvocation *)anInvocation {
    NSLog(@"Stub called: %@ in %@", NSStringFromSelector([anInvocation selector]), [self class]);
}

@end
