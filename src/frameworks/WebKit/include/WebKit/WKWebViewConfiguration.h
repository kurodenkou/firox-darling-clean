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

#pragma once

#import <Foundation/Foundation.h>

@protocol WKURLSchemeHandler;
@class WKPreferences;
@class WKProcessPool;
@class _WKVisitedLinkStore;
@class WKWebpagePreferences;
@class WKUserContentController;
@class WKWebsiteDataStore;

@interface WKWebViewConfiguration : NSObject <NSCopying> {
@private
    WKPreferences *_preferences;
    WKWebpagePreferences *_defaultWebpagePreferences;
    WKUserContentController *_userContentController;
    NSString *_applicationNameForUserAgent;
    WKWebsiteDataStore *_websiteDataStore;
    NSMutableDictionary *_schemeHandlers;
    WKProcessPool *_processPool;
    _WKVisitedLinkStore *_visitedLinkStore;
    CGFloat _sampledPageTopColorMinHeight;
    CGFloat _sampledPageTopColorMaxDifference;
    BOOL _allowTopNavigationToDataURLs;
    BOOL _allowsAirPlayForMediaPlayback;
    BOOL _serviceControlsEnabled;
    BOOL _initialCapitalizationEnabled;
    double _cpuLimit;
    BOOL _upgradeKnownHostsToHTTPS;
}

@property (nonatomic, copy) NSString *applicationNameForUserAgent;
@property (nonatomic, retain) WKPreferences *preferences;
@property (nonatomic, copy) WKWebpagePreferences *defaultWebpagePreferences;
@property (nonatomic, retain) WKUserContentController *userContentController;
@property (nonatomic, retain) WKWebsiteDataStore *websiteDataStore;
@property (nonatomic, retain) WKProcessPool *processPool;
@property (nonatomic, retain, setter=_setVisitedLinkStore:) _WKVisitedLinkStore *_visitedLinkStore;
@property (nonatomic, setter=_setSampledPageTopColorMinHeight:) CGFloat _sampledPageTopColorMinHeight;
@property (nonatomic, setter=_setSampledPageTopColorMaxDifference:) CGFloat _sampledPageTopColorMaxDifference;
@property (nonatomic, setter=_setAllowTopNavigationToDataURLs:) BOOL _allowTopNavigationToDataURLs;
@property (nonatomic) BOOL allowsAirPlayForMediaPlayback;
@property (nonatomic, setter=_setServiceControlsEnabled:) BOOL _serviceControlsEnabled;
@property (nonatomic, setter=_setInitialCapitalizationEnabled:) BOOL _initialCapitalizationEnabled;
@property (nonatomic, setter=_setCPULimit:) double _cpuLimit;
@property (nonatomic) BOOL upgradeKnownHostsToHTTPS;

- (void)setURLSchemeHandler:(id<WKURLSchemeHandler>)handler forURLScheme:(NSString *)scheme;
- (id<WKURLSchemeHandler>)urlSchemeHandlerForURLScheme:(NSString *)scheme;
@end
