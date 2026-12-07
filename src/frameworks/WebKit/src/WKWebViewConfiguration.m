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

#import <WebKit/WKWebViewConfiguration.h>

#import <WebKit/WKPreferences.h>
#import <WebKit/WKProcessPool.h>
#import <WebKit/_WKVisitedLinkStore.h>
#import <WebKit/WKWebpagePreferences.h>
#import <WebKit/WKUserContentController.h>
#import <WebKit/WKWebsiteDataStore.h>

static BOOL validCustomScheme(NSString *scheme)
{
    if (!scheme.length)
        return NO;
    for (NSUInteger i = 0; i < scheme.length; ++i) {
        unichar ch = [scheme characterAtIndex:i];
        if ((ch >= 'a' && ch <= 'z') || (i && ((ch >= '0' && ch <= '9') ||
            ch == '+' || ch == '-' || ch == '.')))
            continue;
        return NO;
    }
    return ![@[@"http", @"https", @"file", @"ftp", @"data", @"about", @"blob", @"javascript", @"ws", @"wss"]
        containsObject:scheme];
}

@implementation WKWebViewConfiguration

@synthesize applicationNameForUserAgent = _applicationNameForUserAgent;
@synthesize preferences = _preferences;
@synthesize defaultWebpagePreferences = _defaultWebpagePreferences;
@synthesize userContentController = _userContentController;
@synthesize websiteDataStore = _websiteDataStore;
@synthesize processPool = _processPool;
@synthesize _visitedLinkStore = _visitedLinkStore;
@synthesize _sampledPageTopColorMinHeight, _sampledPageTopColorMaxDifference;
@synthesize allowsAirPlayForMediaPlayback = _allowsAirPlayForMediaPlayback;
@synthesize _serviceControlsEnabled = _serviceControlsEnabled;
@synthesize _initialCapitalizationEnabled = _initialCapitalizationEnabled;
@synthesize _cpuLimit = _cpuLimit;
@synthesize upgradeKnownHostsToHTTPS = _upgradeKnownHostsToHTTPS;

- (instancetype)init
{
    self = [super init];
    if (self) {
        _preferences = [[WKPreferences alloc] init];
        _defaultWebpagePreferences = [[WKWebpagePreferences alloc] init];
        _userContentController = [[WKUserContentController alloc] init];
        _websiteDataStore = [[WKWebsiteDataStore defaultDataStore] retain];
        _processPool = [[WKProcessPool alloc] init];
        _visitedLinkStore = [[_WKVisitedLinkStore alloc] init];
    }
    return self;
}

- (id)copyWithZone:(NSZone *)zone
{
    WKWebViewConfiguration *copy = [[[self class] allocWithZone:zone] init];
    copy.applicationNameForUserAgent = self.applicationNameForUserAgent;
    copy.preferences = self.preferences;
    copy.defaultWebpagePreferences = self.defaultWebpagePreferences;
    copy.userContentController = self.userContentController;
    copy.websiteDataStore = self.websiteDataStore;
    copy.processPool = self.processPool;
    copy._visitedLinkStore = self._visitedLinkStore;
    copy._sampledPageTopColorMinHeight = self._sampledPageTopColorMinHeight;
    copy._sampledPageTopColorMaxDifference = self._sampledPageTopColorMaxDifference;
    copy._allowTopNavigationToDataURLs = self._allowTopNavigationToDataURLs;
    copy.allowsAirPlayForMediaPlayback = self.allowsAirPlayForMediaPlayback;
    copy._serviceControlsEnabled = self._serviceControlsEnabled;
    copy._initialCapitalizationEnabled = self._initialCapitalizationEnabled;
    copy._cpuLimit = self._cpuLimit;
    copy.upgradeKnownHostsToHTTPS = self.upgradeKnownHostsToHTTPS;
    copy->_schemeHandlers = [_schemeHandlers mutableCopy];
    return copy;
}

- (void)setURLSchemeHandler:(id<WKURLSchemeHandler>)handler forURLScheme:(NSString *)scheme
{
    NSString *name = [scheme lowercaseString];
    if (!validCustomScheme(name) || (handler && [_schemeHandlers objectForKey:name]))
        [NSException raise:NSInvalidArgumentException format:@"Cannot register scheme %@", scheme];
    if (handler) {
        if (!_schemeHandlers)
            _schemeHandlers = [[NSMutableDictionary alloc] init];
        [_schemeHandlers setObject:handler forKey:name];
    } else {
        [_schemeHandlers removeObjectForKey:name];
    }
}

- (id<WKURLSchemeHandler>)urlSchemeHandlerForURLScheme:(NSString *)scheme
{
    return scheme ? [_schemeHandlers objectForKey:[scheme lowercaseString]] : nil;
}

- (NSArray *)_registeredSchemes
{
    return [_schemeHandlers allKeys];
}

- (void)dealloc
{
    [_applicationNameForUserAgent release];
    [_preferences release];
    [_defaultWebpagePreferences release];
    [_userContentController release];
    [_websiteDataStore release];
    [_schemeHandlers release];
    [_processPool release];
    [_visitedLinkStore release];
    [super dealloc];
}

@end
