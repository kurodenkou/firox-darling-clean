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

#pragma once

@interface _WKWebsiteDataStoreConfiguration : NSObject <NSCopying> {
    BOOL _persistent;
    BOOL _networkCacheSpeculativeValidationEnabled;
    BOOL _fastServerTrustEvaluationEnabled;
    BOOL _preventsSystemHTTPProxyAuthentication;
    NSURL *_generalStorageDirectory;
    NSURL *_networkCacheDirectory;
    NSURL *_hstsStorageDirectory;
    NSURL *_mediaCacheDirectory;
    NSURL *_alternativeServicesStorageDirectory;
}

- (instancetype)initNonPersistentConfiguration;
@property (nonatomic, readonly, getter=isPersistent) BOOL persistent;
@property (nonatomic, copy) NSURL *generalStorageDirectory;
@property (nonatomic, copy) NSURL *networkCacheDirectory;
@property (nonatomic, copy, setter=setHSTSStorageDirectory:) NSURL *hstsStorageDirectory;
@property (nonatomic, copy) NSURL *mediaCacheDirectory;
@property (nonatomic, copy) NSURL *alternativeServicesStorageDirectory;
@property (nonatomic) BOOL networkCacheSpeculativeValidationEnabled;
@property (nonatomic) BOOL fastServerTrustEvaluationEnabled;
@property (nonatomic) BOOL preventsSystemHTTPProxyAuthentication;

@end
