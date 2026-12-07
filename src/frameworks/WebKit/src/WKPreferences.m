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

#import <WebKit/WKPreferences.h>
#import <WebKit/_WKInternalDebugFeature.h>
#include <dispatch/dispatch.h>

#include <math.h>
#include <stdint.h>

static NSString * const compositingFeatureKey = @"ShowDebugBorders";

@implementation _WKFeature

@synthesize key = _key, name = _name, details = _details;

- (instancetype)_initWithKey:(NSString *)key name:(NSString *)name details:(NSString *)details
{
    self = [super init];
    if (self) {
        _key = [key copy];
        _name = [name copy];
        _details = [details copy];
    }
    return self;
}

- (BOOL)defaultValue { return NO; }
- (NSInteger)category { return 0; }
- (BOOL)isHidden { return NO; }

- (void)dealloc
{
    [_key release];
    [_name release];
    [_details release];
    [super dealloc];
}

@end

@implementation _WKInternalDebugFeature
@end

NSString *const DarlingWebKitPlatformFeatureChanged = @"DarlingWebKitPlatformFeatureChanged";

@implementation WKPreferences

@synthesize javaScriptEnabled = _javaScriptEnabled;
@synthesize minimumFontSize = _minimumFontSize;
@synthesize compositingIndicatorsVisible = _compositingIndicatorsVisible;
@synthesize mediaDevicesEnabled = _mediaDevicesEnabled;
@synthesize mediaStreamEnabled = _mediaStreamEnabled;
@synthesize storageBlockingPolicy = _storageBlockingPolicy;

- (NSInteger)_storageBlockingPolicy
{
    return self.storageBlockingPolicy;
}

- (void)_setStorageBlockingPolicy:(NSInteger)policy
{
    if (policy < 0 || policy > 2)
        [NSException raise:NSInvalidArgumentException format:@"Invalid storage blocking policy %ld", (long)policy];
    self.storageBlockingPolicy = policy;
}
@synthesize developerExtrasEnabled = _developerExtrasEnabled;

- (BOOL)_developerExtrasEnabled
{
    return self.developerExtrasEnabled;
}

- (void)_setDeveloperExtrasEnabled:(BOOL)enabled
{
    self.developerExtrasEnabled = enabled;
}
@synthesize fullScreenEnabled = _fullScreenEnabled;

- (BOOL)_fullScreenEnabled
{
    return self.fullScreenEnabled;
}

- (void)_setFullScreenEnabled:(BOOL)enabled
{
    self.fullScreenEnabled = enabled;
}

@synthesize mediaSourceEnabled = _mediaSourceEnabled;

- (BOOL)_mediaSourceEnabled
{
    return self.mediaSourceEnabled;
}

- (void)_setMediaSourceEnabled:(BOOL)enabled
{
    self.mediaSourceEnabled = enabled;
}


- (BOOL)_mediaDevicesEnabled
{
    return self.mediaDevicesEnabled;
}

- (void)_setMediaDevicesEnabled:(BOOL)enabled
{
    self.mediaDevicesEnabled = enabled;
}

- (BOOL)_mediaStreamEnabled
{
    return self.mediaStreamEnabled;
}

- (void)_setMediaStreamEnabled:(BOOL)enabled
{
    self.mediaStreamEnabled = enabled;
}

- (BOOL)_avFoundationEnabled
{
    return _avFoundationEnabled;
}

- (void)_setAVFoundationEnabled:(BOOL)enabled
{
    // AVFoundation selection is Cocoa-specific. GTK uses its platform media backend.
    _avFoundationEnabled = enabled;
}

- (NSDictionary *)_platformFeatures
{
    return [[_platformFeatures copy] autorelease];
}

- (void)_setPlatformFeature:(NSString *)identifier value:(id)value
{
    if (!_platformFeatures)
        _platformFeatures = [[NSMutableDictionary alloc] init];
    if ([_platformFeatures[identifier] isEqual:value])
        return;
    _platformFeatures[identifier] = value;
    [[NSNotificationCenter defaultCenter] postNotificationName:DarlingWebKitPlatformFeatureChanged
        object:self userInfo:@{identifier: value}];
}

#define WEBKIT_PLATFORM_FEATURE(setter, identifier) \
    - (void)setter:(BOOL)enabled { [self _setPlatformFeature:@identifier value:@(enabled)]; }

WEBKIT_PLATFORM_FEATURE(setTabFocusesLinks, "TabFocusesLinks")
WEBKIT_PLATFORM_FEATURE(_setAllowFileAccessFromFileURLs, "AllowFileAccessFromFileURLs")
WEBKIT_PLATFORM_FEATURE(_setWebSecurityEnabled, "WebSecurity")
WEBKIT_PLATFORM_FEATURE(_setDNSPrefetchingEnabled, "DNSPrefetching")
WEBKIT_PLATFORM_FEATURE(_setNotificationsEnabled, "Notifications")
WEBKIT_PLATFORM_FEATURE(_setPeerConnectionEnabled, "PeerConnection")
WEBKIT_PLATFORM_FEATURE(_setShouldAllowUserInstalledFonts, "ShouldAllowUserInstalledFonts")
WEBKIT_PLATFORM_FEATURE(setFraudulentWebsiteWarningEnabled, "FraudulentWebsiteWarning")
WEBKIT_PLATFORM_FEATURE(setJavaScriptCanOpenWindowsAutomatically, "JavaScriptCanOpenWindowsAutomatically")
WEBKIT_PLATFORM_FEATURE(_setScreenCaptureEnabled, "ScreenCapture")
WEBKIT_PLATFORM_FEATURE(_setSpeechRecognitionEnabled, "SpeechRecognition")
WEBKIT_PLATFORM_FEATURE(_setPushAPIEnabled, "PushAPI")
WEBKIT_PLATFORM_FEATURE(_setAllowsPictureInPictureMediaPlayback, "AllowsPictureInPictureMediaPlayback")
WEBKIT_PLATFORM_FEATURE(_setHiddenPageDOMTimerThrottlingEnabled, "HiddenPageDOMTimerThrottling")
WEBKIT_PLATFORM_FEATURE(_setHiddenPageDOMTimerThrottlingAutoIncreases, "HiddenPageDOMTimerThrottlingAutoIncreases")
WEBKIT_PLATFORM_FEATURE(_setUsesPageCache, "UsesBackForwardCache")
WEBKIT_PLATFORM_FEATURE(_setCanvasUsesAcceleratedDrawing, "CanvasUsesAcceleratedDrawing")
WEBKIT_PLATFORM_FEATURE(_setAcceleratedCompositingEnabled, "AcceleratedCompositing")
WEBKIT_PLATFORM_FEATURE(_setAcceleratedDrawingEnabled, "AcceleratedDrawing")
WEBKIT_PLATFORM_FEATURE(_setNeedsStorageAccessFromFileURLsQuirk, "NeedsStorageAccessFromFileURLsQuirk")
WEBKIT_PLATFORM_FEATURE(_setBackspaceKeyNavigationEnabled, "BackspaceKeyNavigation")
WEBKIT_PLATFORM_FEATURE(_setShouldSuppressKeyboardInputDuringProvisionalNavigation, "ShouldSuppressTextInputFromEditingDuringProvisionalNavigation")
WEBKIT_PLATFORM_FEATURE(_setInvisibleMediaAutoplayNotPermitted, "InvisibleAutoplayNotPermitted")
WEBKIT_PLATFORM_FEATURE(_setWantsBalancedSetDefersLoadingBehavior, "WantsBalancedSetDefersLoadingBehavior")
WEBKIT_PLATFORM_FEATURE(_setAggressiveTileRetentionEnabled, "AggressiveTileRetention")
WEBKIT_PLATFORM_FEATURE(_setAllowsInlineMediaPlayback, "AllowsInlineMediaPlayback")
WEBKIT_PLATFORM_FEATURE(_setSuppressesIncrementalRendering, "SuppressesIncrementalRendering")
WEBKIT_PLATFORM_FEATURE(_setJavaScriptCanAccessClipboard, "JavaScriptCanAccessClipboard")
WEBKIT_PLATFORM_FEATURE(_setWebGLEnabled, "WebGL")
#undef WEBKIT_PLATFORM_FEATURE

- (BOOL)tabFocusesLinks
{
    return [_platformFeatures[@"TabFocusesLinks"] boolValue];
}

- (void)_setStandardFontFamily:(NSString *)name
{
    [self _setPlatformFeature:@"StandardFontFamily" value:[[name copy] autorelease] ?: @""];
}

- (void)_setFixedPitchFontFamily:(NSString *)name
{
    [self _setPlatformFeature:@"FixedPitchFontFamily" value:[[name copy] autorelease] ?: @""];
}

- (void)_setDefaultFontSize:(NSUInteger)size
{
    [self _setPlatformFeature:@"DefaultFontSize" value:@(MIN(size, UINT32_MAX))];
}

- (void)_setDefaultFixedPitchFontSize:(NSUInteger)size
{
    [self _setPlatformFeature:@"DefaultFixedPitchFontSize" value:@(MIN(size, UINT32_MAX))];
}

// These selectors remain available on WebKit builds without these backends.
- (BOOL)_applePayEnabled { return NO; }
- (void)_setApplePayEnabled:(BOOL)enabled { (void)enabled; }
- (BOOL)_applePayCapabilityDisclosureAllowed { return NO; }
- (void)_setApplePayCapabilityDisclosureAllowed:(BOOL)allowed { (void)allowed; }
- (BOOL)_offlineApplicationCacheIsEnabled { return NO; }
- (void)_setOfflineApplicationCacheIsEnabled:(BOOL)enabled { (void)enabled; }

- (void)dealloc
{
    [_platformFeatures release];
    [super dealloc];
}

+ (NSArray<_WKInternalDebugFeature *> *)_internalDebugFeatures
{
    static NSArray *features;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        _WKInternalDebugFeature *feature = [[_WKInternalDebugFeature alloc]
            _initWithKey:compositingFeatureKey name:@"Show Compositing Indicators"
                 details:@"Draw WebKitGTK compositing borders and repaint counters."];
        features = [[NSArray alloc] initWithObjects:feature, nil];
        [feature release];
    });
    return features;
}

- (BOOL)_isEnabledForInternalDebugFeature:(_WKInternalDebugFeature *)feature
{
    return [feature.key isEqualToString:compositingFeatureKey] && self.compositingIndicatorsVisible;
}

- (void)_setEnabled:(BOOL)enabled forInternalDebugFeature:(_WKInternalDebugFeature *)feature
{
    if ([feature.key isEqualToString:compositingFeatureKey])
        self.compositingIndicatorsVisible = enabled;
}

+ (NSArray<_WKExperimentalFeature *> *)_experimentalFeatures
{
    return @[];
}

- (void)setMinimumFontSize:(CGFloat)size
{
    if (!isfinite(size) || size < 0 || (double)size > UINT32_MAX)
        [NSException raise:NSInvalidArgumentException format:@"Minimum font size is outside the supported range"];
    _minimumFontSize = size;
}

- (instancetype)init
{
    self = [super init];
    if (self) {
        _javaScriptEnabled = YES;
        _mediaStreamEnabled = YES;
        _fullScreenEnabled = YES;
        _mediaSourceEnabled = YES;
    }
    return self;
}

@end
