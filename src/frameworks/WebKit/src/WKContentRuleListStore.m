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

#import <WebKit/WKContentRuleListStore.h>
#import <WebKit/WKError.h>
#import <dispatch/dispatch.h>

@implementation WKContentRuleListStore

+ (instancetype)defaultStore {
    static WKContentRuleListStore *store;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        NSURL *library = [[[NSFileManager defaultManager] URLsForDirectory:NSLibraryDirectory
                                                               inDomains:NSUserDomainMask] firstObject];
        NSURL *directory = [[library URLByAppendingPathComponent:@"WebKit" isDirectory:YES]
            URLByAppendingPathComponent:@"ContentRuleLists" isDirectory:YES];
        store = [[self storeWithURL:directory] retain];
    });
    return store;
}

+ (instancetype)storeWithURL:(NSURL *)url {
    if (![url isFileURL])
        return nil;
    WKContentRuleListStore *store = [[[self alloc] init] autorelease];
    store->_directory = [url copy];
    return store;
}

- (void)dealloc {
    [_directory release];
    [super dealloc];
}

- (void)compileContentRuleListForIdentifier:(NSString *)identifier
                     encodedContentRuleList:(NSString *)source
                          completionHandler:(void (^)(WKContentRuleList *, NSError *))completionHandler {
    if (completionHandler)
        dispatch_async(dispatch_get_main_queue(), ^{
            NSError *error = [NSError errorWithDomain:WKErrorDomain
                code:WKErrorContentRuleListStoreCompileFailed
                userInfo:@{NSLocalizedDescriptionKey: @"Content rule list compilation is unavailable."}];
            completionHandler(nil, error);
        });
}

- (void)lookUpContentRuleListForIdentifier:(NSString *)identifier
                        completionHandler:(void (^)(WKContentRuleList *, NSError *))completionHandler {
    if (completionHandler)
        dispatch_async(dispatch_get_main_queue(), ^{
            NSError *error = [NSError errorWithDomain:WKErrorDomain
                code:WKErrorContentRuleListStoreLookUpFailed
                userInfo:@{NSLocalizedDescriptionKey: @"The content rule list was not found."}];
            completionHandler(nil, error);
        });
}

- (NSMethodSignature *)methodSignatureForSelector:(SEL)aSelector {
    return [NSMethodSignature signatureWithObjCTypes: "v@:"];
}

- (void)forwardInvocation:(NSInvocation *)anInvocation {
    NSLog(@"Stub called: %@ in %@", NSStringFromSelector([anInvocation selector]), [self class]);
}

@end
