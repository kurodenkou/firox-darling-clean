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

#include <Foundation/Foundation.h>

@class WKWebView;
FOUNDATION_EXPORT NSString *const WKWebsiteDataTypeCookies;
FOUNDATION_EXPORT NSString *const WKWebsiteDataTypeDiskCache;
FOUNDATION_EXPORT NSString *const WKWebsiteDataTypeFetchCache;
FOUNDATION_EXPORT NSString *const WKWebsiteDataTypeIndexedDBDatabases;
FOUNDATION_EXPORT NSString *const WKWebsiteDataTypeLocalStorage;
FOUNDATION_EXPORT NSString *const WKWebsiteDataTypeMemoryCache;
FOUNDATION_EXPORT NSString *const WKWebsiteDataTypeOfflineWebApplicationCache;
FOUNDATION_EXPORT NSString *const WKWebsiteDataTypeServiceWorkerRegistrations;
FOUNDATION_EXPORT NSString *const WKWebsiteDataTypeWebSQLDatabases;

@class _WKResourceLoadStatisticsThirdParty;
@class _WKWebsiteDataStoreConfiguration;
@class WKHTTPCookieStore;

@interface WKWebsiteDataStore : NSObject {
    NSMutableArray *_engines;
    BOOL _statisticsConfigured;
    BOOL _statisticsEnabled;
    BOOL _persistent;
    _WKWebsiteDataStoreConfiguration *_storeConfiguration;
    WKHTTPCookieStore *_cookieStore;
}

+ (WKWebsiteDataStore *)defaultDataStore;
+ (WKWebsiteDataStore *)nonPersistentDataStore;
@property (readonly, getter=isPersistent) BOOL persistent;
@property (readonly) WKHTTPCookieStore *httpCookieStore;
- (instancetype)_initWithConfiguration:(_WKWebsiteDataStoreConfiguration *)configuration;
- (_WKWebsiteDataStoreConfiguration *)_configuration;
- (void)_setResourceLoadStatisticsEnabled:(BOOL)enabled;
- (void)_getResourceLoadStatisticsDataSummary:(void (^)(NSArray<_WKResourceLoadStatisticsThirdParty *> *summary))completion;

- (void)_loadedSubresourceDomainsFor:(WKWebView *)view
    completionHandler:(void (^)(NSArray<NSString *> *))completion;
- (void)_clearLoadedSubresourceDomainsFor:(WKWebView *)view;

@end
