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

#import <WebKit/_WKWebsiteDataStoreConfiguration.h>

@implementation _WKWebsiteDataStoreConfiguration

@synthesize persistent = _persistent, generalStorageDirectory = _generalStorageDirectory;
@synthesize networkCacheDirectory = _networkCacheDirectory, hstsStorageDirectory = _hstsStorageDirectory;
@synthesize mediaCacheDirectory = _mediaCacheDirectory, alternativeServicesStorageDirectory = _alternativeServicesStorageDirectory;
@synthesize networkCacheSpeculativeValidationEnabled = _networkCacheSpeculativeValidationEnabled;
@synthesize fastServerTrustEvaluationEnabled = _fastServerTrustEvaluationEnabled;
@synthesize preventsSystemHTTPProxyAuthentication = _preventsSystemHTTPProxyAuthentication;

- (instancetype)init
{
    self = [super init];
    if (self)
        _persistent = YES;
    return self;
}

- (instancetype)initNonPersistentConfiguration
{
    return [super init];
}

- (id)copyWithZone:(NSZone *)zone
{
    _WKWebsiteDataStoreConfiguration *copy = NSCopyObject(self, 0, zone);
    copy->_generalStorageDirectory = [_generalStorageDirectory copy];
    copy->_networkCacheDirectory = [_networkCacheDirectory copy];
    copy->_hstsStorageDirectory = [_hstsStorageDirectory copy];
    copy->_mediaCacheDirectory = [_mediaCacheDirectory copy];
    copy->_alternativeServicesStorageDirectory = [_alternativeServicesStorageDirectory copy];
    return copy;
}

- (void)dealloc
{
    [_generalStorageDirectory release];
    [_networkCacheDirectory release];
    [_hstsStorageDirectory release];
    [_mediaCacheDirectory release];
    [_alternativeServicesStorageDirectory release];
    [super dealloc];
}

@end
