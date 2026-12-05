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

@class NSImage;
@protocol WKNavigationDelegate;
@protocol WKUIDelegate;
@class WKNavigation;
@class WKContentWorld;
@class WKFrameInfo;
@class WKFindConfiguration;
@class WKFindResult;
@class WKBackForwardList;
@class WKBackForwardListItem;
@class WKSnapshotConfiguration;
struct WebKitGTKView;
@class WKWebViewConfiguration;

@interface WKWebView : NSView {
@private
    WKWebViewConfiguration *_configuration;
    struct WebKitGTKView *_engine;
    NSTimer *_webTimer;
    NSImage *_webImage;
    NSString *_customUserAgent;
    CGFloat _pageZoom;
    NSURL *_pageURL;
    NSString *_pageTitle;
    double _estimatedProgress;
    BOOL _loading;
    BOOL _canGoBack;
    BOOL _canGoForward;
    BOOL _inspectable;
    NSUInteger _paintedRevision;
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
@property (nonatomic, getter=isInspectable) BOOL inspectable;
@property (nonatomic, readonly, copy) NSURL *URL;
@property (nonatomic, readonly, copy) NSString *title;
@property (nonatomic, readonly, getter=isLoading) BOOL loading;
@property (nonatomic, readonly) double estimatedProgress;
@property (nonatomic, readonly) WKBackForwardList *backForwardList;
@property (nonatomic, readonly) BOOL canGoBack;
@property (nonatomic, readonly) BOOL canGoForward;

- (WKNavigation *)loadRequest:(NSURLRequest *)request;
- (WKNavigation *)loadData:(NSData *)data MIMEType:(NSString *)MIMEType
    characterEncodingName:(NSString *)encoding baseURL:(NSURL *)baseURL;
- (WKNavigation *)loadHTMLString:(NSString *)string baseURL:(NSURL *)baseURL;
- (WKNavigation *)reload;
- (WKNavigation *)reloadFromOrigin;
- (WKNavigation *)goToBackForwardListItem:(WKBackForwardListItem *)item;
- (WKNavigation *)goBack;
- (WKNavigation *)goForward;
- (void)stopLoading;
- (void)findString:(NSString *)string withConfiguration:(WKFindConfiguration *)configuration
    completionHandler:(void (^)(WKFindResult *result))completionHandler;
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
