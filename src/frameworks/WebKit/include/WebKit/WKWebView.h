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

#ifndef DARLING_WKWEBVIEW_H
#define DARLING_WKWEBVIEW_H

#import <AppKit/NSView.h>
#import <Security/SecTrust.h>

@class NSImage;
@class NSMapTable;
@protocol WKNavigationDelegate;
@protocol WKUIDelegate;
@class WKNavigation;
@class WKDownload;
@class WKContentWorld;
@class WKFrameInfo;
@class WKFindConfiguration;
@class WKFindResult;
@class WKBackForwardList;
@class WKBackForwardListItem;
@class WKSnapshotConfiguration;
@class WKPDFConfiguration;
@class _WKApplicationManifest;
@class _WKFrameTreeNode;
@class _WKInspector;
@class _WKTextManipulationConfiguration, _WKTextManipulationItem;
@protocol _WKTextManipulationDelegate;
struct WebKitGTKView;
@class WKWebViewConfiguration;

@class NSColor;

@class _WKRemoteObjectRegistry;

typedef NS_ENUM(NSInteger, WKMediaCaptureState) {
    WKMediaCaptureStateNone,
    WKMediaCaptureStateActive,
    WKMediaCaptureStateMuted,
};

@interface WKWebView : NSView {
@private
    WKWebViewConfiguration *_configuration;
    struct WebKitGTKView *_engine;
    NSTimer *_webTimer;
    NSMutableDictionary *_schemeTasks;
    NSHashTable *_resourceInterceptorDelegates;
    NSMapTable *_privateDelegates;
    BOOL _lastNavigationFailed;
    _WKRemoteObjectRegistry *_remoteObjectRegistry;
    NSImage *_webImage;
    NSColor *_sampledPageTopColor;
    NSColor *_underPageBackgroundColorOverride;
    NSColor *_backgroundColor;
    NSColor *_themeColor;
    NSUInteger _themeColorGeneration;
    NSString *_customUserAgent;
    CGFloat _pageZoom;
    CGFloat _textZoom;
    CGFloat _magnification;
    NSInteger _overlayScrollbarStyle;
    CGFloat _topContentInset;
    BOOL _automaticallyAdjustsContentInsets;
    NSURL *_pageURL;
    NSString *_pageTitle;
    double _estimatedProgress;
    BOOL _loading;
    BOOL _addsVisitedLinks;
    BOOL _canGoBack;
    BOOL _playingAudio;
    WKMediaCaptureState _cameraCaptureState;
    WKMediaCaptureState _microphoneCaptureState;
    BOOL _pageAudioMuted;
    BOOL _closeScheduled;
    NSUInteger _pagePollDepth;
    BOOL _playingVideo;
    NSTimeInterval _lastVideoStateQuery;
    BOOL _hasOnlySecureContent;
    BOOL _useSystemAppearance;
    BOOL _inFullscreen;
    BOOL _usePlatformFindUI;
    BOOL _allowsBackForwardNavigationGestures;
    BOOL _allowsMagnification;
    BOOL _canGoForward;
    BOOL _inspectable;
    _WKInspector *_darlingInspector;
    NSHashTable *_textManipulationDelegates;
    NSMutableDictionary *_textManipulationTargets;
    NSUInteger _textManipulationGeneration;
    NSUInteger _paintedRevision;
    NSUInteger _observedRenderingProgressEvents;
    BOOL _awaitingFirstPagePaint;
    NSHashTable *_navigationDelegates;
    NSHashTable *_UIDelegates;
    NSMutableDictionary *_navigations;
    WKNavigation *_pageNavigation;
    WKBackForwardList *_backForwardList;
}

- (instancetype)initWithFrame:(NSRect)frame configuration:(WKWebViewConfiguration *)configuration;
@property (nonatomic, weak) id <WKNavigationDelegate> navigationDelegate;
@property (nonatomic, weak) id <WKUIDelegate> UIDelegate;
@property (nonatomic, readonly, copy) WKWebViewConfiguration *configuration;
@property (nonatomic, copy) NSString *customUserAgent;
@property (nonatomic) CGFloat pageZoom;
@property (nonatomic) BOOL allowsBackForwardNavigationGestures;
@property (nonatomic) BOOL allowsMagnification;
@property (nonatomic) CGFloat magnification;
@property (nonatomic, getter=isInspectable) BOOL inspectable;
@property (nonatomic, readonly, copy) NSURL *URL;
@property (nonatomic, readonly, copy) NSString *title;
@property (nonatomic, readonly, retain) NSColor *themeColor;
@property (nonatomic, copy) NSColor *underPageBackgroundColor;
@property (nonatomic, readonly, getter=isLoading) BOOL loading;
@property (nonatomic, readonly) double estimatedProgress;
@property (nonatomic, readonly) WKBackForwardList *backForwardList;
@property (nonatomic, readonly) BOOL canGoBack;
@property (nonatomic, readonly) BOOL hasOnlySecureContent;
@property (nonatomic, readonly) WKMediaCaptureState cameraCaptureState;
@property (nonatomic, readonly) WKMediaCaptureState microphoneCaptureState;
@property (nonatomic, readonly) SecTrustRef serverTrust;
- (BOOL)_negotiatedLegacyTLS;
- (BOOL)_useSystemAppearance;
- (void)_setUseSystemAppearance:(BOOL)enabled;
- (BOOL)_isPlayingAudio;
@property (nonatomic, readonly) BOOL canGoForward;

- (WKNavigation *)loadRequest:(NSURLRequest *)request;
- (void)startDownloadUsingRequest:(NSURLRequest *)request completionHandler:(void (^)(WKDownload *download))completionHandler;
- (void)resumeDownloadFromResumeData:(NSData *)resumeData completionHandler:(void (^)(WKDownload *download))completionHandler;
- (WKNavigation *)loadData:(NSData *)data MIMEType:(NSString *)MIMEType
    characterEncodingName:(NSString *)encoding baseURL:(NSURL *)baseURL;
- (WKNavigation *)loadHTMLString:(NSString *)string baseURL:(NSURL *)baseURL;
- (WKNavigation *)loadSimulatedRequest:(NSURLRequest *)request responseHTMLString:(NSString *)string;
- (WKNavigation *)reload;
- (WKNavigation *)reloadFromOrigin;
- (WKNavigation *)goToBackForwardListItem:(WKBackForwardListItem *)item;
- (WKNavigation *)goBack;
- (WKNavigation *)goForward;
- (void)stopLoading;
- (void)findString:(NSString *)string withConfiguration:(WKFindConfiguration *)configuration
    completionHandler:(void (^)(WKFindResult *result))completionHandler;
- (void)createPDFWithConfiguration:(WKPDFConfiguration *)configuration
    completionHandler:(void (^)(NSData *data, NSError *error))completionHandler;
- (void)_getApplicationManifestWithCompletionHandler:(void (^)(_WKApplicationManifest *manifest))completionHandler;
- (void)_frames:(void (^)(_WKFrameTreeNode *root))completionHandler;
- (_WKInspector *)_inspector;
- (id<_WKTextManipulationDelegate>)_textManipulationDelegate;
- (void)_setTextManipulationDelegate:(id<_WKTextManipulationDelegate>)delegate;
- (void)_startTextManipulationsWithConfiguration:(_WKTextManipulationConfiguration *)configuration completion:(void (^)(void))completion;
- (void)_completeTextManipulation:(_WKTextManipulationItem *)item completion:(void (^)(BOOL))completion;
- (void)_completeTextManipulationForItems:(NSArray<_WKTextManipulationItem *> *)items completion:(void (^)(NSArray<NSError *> *))completion;
- (void)takeSnapshotWithConfiguration:(WKSnapshotConfiguration *)configuration
    completionHandler:(void (^)(NSImage *image, NSError *error))completionHandler;
- (void)evaluateJavaScript:(NSString *)javaScriptString inFrame:(WKFrameInfo *)frame
    inContentWorld:(WKContentWorld *)contentWorld completionHandler:(void (^)(id, NSError *))completionHandler;
- (void)callAsyncJavaScript:(NSString *)functionBody arguments:(NSDictionary<NSString *, id> *)arguments
    inFrame:(WKFrameInfo *)frame inContentWorld:(WKContentWorld *)contentWorld
    completionHandler:(void (^)(id, NSError *))completionHandler;
- (void)evaluateJavaScript:(NSString *)javaScriptString completionHandler:(void (^)(id, NSError *))completionHandler;

@end

#endif
