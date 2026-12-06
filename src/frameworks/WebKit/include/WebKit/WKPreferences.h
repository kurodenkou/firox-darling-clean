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

@class _WKInternalDebugFeature;
@class _WKExperimentalFeature;

@interface WKPreferences : NSObject {
@private
    BOOL _javaScriptEnabled;
    CGFloat _minimumFontSize;
    BOOL _compositingIndicatorsVisible;
    BOOL _mediaDevicesEnabled;
    BOOL _mediaStreamEnabled;
    NSInteger _storageBlockingPolicy;
    BOOL _avFoundationEnabled;
    BOOL _developerExtrasEnabled;
    NSMutableDictionary *_platformFeatures;
    BOOL _fullScreenEnabled;
    BOOL _mediaSourceEnabled;
}

@property (nonatomic) BOOL javaScriptEnabled;
@property (nonatomic) BOOL tabFocusesLinks;
@property (nonatomic) CGFloat minimumFontSize;
@property (nonatomic) BOOL compositingIndicatorsVisible;
@property (nonatomic) BOOL mediaDevicesEnabled;
@property (nonatomic) BOOL mediaStreamEnabled;
@property (nonatomic) NSInteger storageBlockingPolicy;
- (NSInteger)_storageBlockingPolicy;
- (void)_setStorageBlockingPolicy:(NSInteger)policy;
@property (nonatomic) BOOL developerExtrasEnabled;
- (BOOL)_developerExtrasEnabled;
- (void)_setDeveloperExtrasEnabled:(BOOL)enabled;
@property (nonatomic) BOOL fullScreenEnabled;
- (BOOL)_fullScreenEnabled;
- (void)_setFullScreenEnabled:(BOOL)enabled;
@property (nonatomic) BOOL mediaSourceEnabled;
- (BOOL)_mediaSourceEnabled;
- (void)_setMediaSourceEnabled:(BOOL)enabled;
- (BOOL)_mediaDevicesEnabled;
- (void)_setMediaDevicesEnabled:(BOOL)enabled;
- (BOOL)_mediaStreamEnabled;
- (void)_setMediaStreamEnabled:(BOOL)enabled;
- (BOOL)_avFoundationEnabled;
- (void)_setAVFoundationEnabled:(BOOL)enabled;

+ (NSArray<_WKInternalDebugFeature *> *)_internalDebugFeatures;
- (BOOL)_isEnabledForInternalDebugFeature:(_WKInternalDebugFeature *)feature;
- (void)_setEnabled:(BOOL)enabled forInternalDebugFeature:(_WKInternalDebugFeature *)feature;
+ (NSArray<_WKExperimentalFeature *> *)_experimentalFeatures;

@end
