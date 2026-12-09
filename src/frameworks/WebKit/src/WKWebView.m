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

#ifdef DARLING_WEBKIT_APPKIT

#import <AppKit/NSImage.h>
#import <AppKit/NSColor.h>
#import <AppKit/NSBitmapImageRep.h>
#import <CoreGraphics/CGPDFContext.h>
#import <AppKit/NSEvent.h>
#import <AppKit/NSWindow.h>
#import <Foundation/NSMapTable.h>
#import <dispatch/dispatch.h>
#include <math.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#import <WebKit/WebKit.h>
#import <WebKit/WKNavigation.h>
#import <WebKit/WKBackForwardList.h>
#import <WebKit/WKNavigationAction.h>
#import <WebKit/WKNavigationDelegate.h>
#import <WebKit/WKNavigationResponse.h>
#import <WebKit/WKPreferences.h>
#import <WebKit/WKSnapshotConfiguration.h>
#import <WebKit/WKPDFConfiguration.h>
#import <WebKit/_WKApplicationManifest.h>
#import <WebKit/_WKTextManipulation.h>
#import <WebKit/_WKWebsiteDataStoreConfiguration.h>
#import <WebKit/_WKVisitedLinkStore.h>
#import <WebKit/_WKRemoteObjectRegistry.h>
#import <WebKit/WKScriptMessage.h>
#import <WebKit/WKUserContentController.h>
#import <WebKit/WKUserScript.h>
#import <WebKit/WKURLSchemeTask.h>
#import <WebKit/WKUIDelegate.h>
#import <WebKit/WKContentWorld.h>
#import <WebKit/WKFindConfiguration.h>
#import <WebKit/WKFindResult.h>
#import <WebKit/WKError.h>
#import <WebKit/WKWebView.h>
#import <WebKit/WKWebViewConfiguration.h>
#import <WebKit/WKWebpagePreferences.h>

#include "WebKitGTK.h"
#include "WebKitGTKProtocol.h"
#import "WebKitFileURL.h"
#import "WebKitUserContentPrivate.h"
#import "WKDownloadPrivate.h"
#import "WKFrameTreePrivate.h"
#import "WebKitWebsiteDataStorePrivate.h"

static char DarlingWebKitPreferencesContext;

struct DarlingWebKitScriptRequest {
    void (^completion)(id, NSError *);
    BOOL legacyString;
};

static void DarlingWebKitScriptFinished(WebKitGTKScriptStatus status, const char *text, void *data)
{
    struct DarlingWebKitScriptRequest *request = data;
    if (request->completion) {
        NSError *error = nil;
        id result = nil;
        if (status != WebKitGTKScriptSucceeded) {
            WKErrorCode code = WKErrorUnknown;
            if (status == WebKitGTKScriptFailed)
                code = WKErrorJavaScriptExceptionOccurred;
            else if (status == WebKitGTKScriptUnsupportedResult)
                code = WKErrorJavaScriptResultTypeIsUnsupported;
            NSString *description = text ? [NSString stringWithUTF8String:text] : nil;
            error = [NSError errorWithDomain:WKErrorDomain code:code
                userInfo:description ? @{NSLocalizedDescriptionKey: description} : nil];
        } else if (text) {
            NSData *bytes = [NSData dataWithBytes:text length:strlen(text)];
            result = [NSJSONSerialization JSONObjectWithData:bytes
                options:NSJSONReadingAllowFragments error:&error];
        }
        void (^completion)(id, NSError *) = request->completion;
        if (request->legacyString) {
            completion(result, error);
        } else {
            dispatch_async(dispatch_get_main_queue(), ^{
                completion(result, error);
            });
        }
    }
    [request->completion release];
    free(request);
}

@interface WKFindResult (DarlingEngine)
- (instancetype)_initWithMatchFound:(BOOL)found;
@end

static void DarlingWebKitFindFinished(const void *value, size_t length, void *context)
{
    void (^completion)(WKFindResult *) = context;
    if (!completion)
        return;
    BOOL found = length == 1 && *(const unsigned char *)value;
    dispatch_async(dispatch_get_main_queue(), ^{
        WKFindResult *result = [[[WKFindResult alloc] _initWithMatchFound:found] autorelease];
        completion(result);
    });
    [completion release];
}

static void DarlingWebKitLegacyFindFinished(const void *value, size_t length, void *context)
{
    void (^completion)(BOOL) = context;
    completion(length == 1 && *(const unsigned char *)value);
    [completion release];
}

static void DarlingWebKitSnapshotFinished(const void *png, size_t length, void *context)
{
    void (^completion)(NSImage *, NSError *) = context;
    NSData *data = length ? [NSData dataWithBytes:png length:length] : nil;
    dispatch_async(dispatch_get_main_queue(), ^{
        NSImage *image = data ? [[[NSImage alloc] initWithData:data] autorelease] : nil;
        NSError *error = image ? nil : [NSError errorWithDomain:WKErrorDomain code:WKErrorUnknown
            userInfo:@{NSLocalizedDescriptionKey: @"Could not capture the web view snapshot"}];
        completion(image, error);
    });
    [completion release];
}

@interface WKNavigationAction (DarlingPolicy)
- (instancetype)_initWithRequest:(NSURLRequest *)request type:(WKNavigationType)type
    modifiers:(NSEventModifierFlags)modifiers buttonNumber:(NSInteger)buttonNumber;
@end

@interface WKBackForwardList (DarlingHistory)
- (uint32_t)_identifierForItem:(WKBackForwardListItem *)item;
- (void)_replaceHistory:(const void *)bytes length:(size_t)length;
@end

static void DarlingWebKitHistoryChanged(const void *bytes, size_t length, void *data)
{
    [(WKBackForwardList *)data _replaceHistory:bytes length:length];
}

@interface WKNavigationResponse (DarlingPolicy)
- (instancetype)_initWithResponse:(NSURLResponse *)response mainFrame:(BOOL)mainFrame canShowMIMEType:(BOOL)canShow;
@end

@interface WKScriptMessage (DarlingMessages)
- (instancetype)_initWithName:(NSString *)name body:(id)body webView:(WKWebView *)webView
    world:(WKContentWorld *)world;
@end

@interface WKUserContentController (DarlingMessages)
- (NSArray *)_messageHandlerNames;
- (NSString *)_messageHandlerWorldForName:(NSString *)name;
- (BOOL)_messageHandlerExpectsReply:(NSString *)name;
- (id)_messageHandlerForName:(NSString *)name world:(NSString *)world withReply:(BOOL)withReply
    contentWorld:(WKContentWorld **)contentWorld;
@end

@interface WKContentWorld (DarlingEngine)
- (NSString *)_engineName;
@end

@interface WKUserScript (DarlingEngine)
- (WKContentWorld *)_contentWorld;
- (NSData *)_includePatterns;
- (NSData *)_excludePatterns;
- (BOOL)_isDeferred;
@end

@interface WKWebView ()
- (void)_updateWebContent;
- (void)_receiveDialog:(uint32_t)kind tag:(uint32_t)tag error:(const WebKitGTKLoadError *)error defaultText:(const char *)text;
- (void)_queuePageState:(WebKitGTKPageState)state;
- (void)_receivePageMessage:(const char *)name world:(const char *)world JSON:(const char *)json tag:(uint32_t)tag;
- (BOOL)_requestPolicy:(WebKitGTKPolicyInfo)action tag:(uint32_t)tag URI:(const char *)uri detail:(const char *)detail
    headers:(const char *)bytes length:(size_t)length;
- (void)_loadEvent:(WebKitGTKLoadEvent)event tag:(uint32_t)tag error:(const WebKitGTKLoadError *)error;
@end

static void DarlingWebKitDialog(uint32_t tag, uint32_t kind, const char *message, const char *text,
    void *dialog, void *data)
{
    (void)dialog;
    [(WKWebView *)data _receiveDialog:kind tag:tag message:message defaultText:text];
}

static void DarlingWebKitPageMessage(const char *name, const char *world, const char *json,
    uint32_t tag, void *reply, void *data)
{
    (void)reply;
    [(WKWebView *)data _receivePageMessage:name world:world JSON:json tag:tag];
}

static void DarlingWebKitPageState(WebKitGTKPageState state, void *data)
{
    [(WKWebView *)data _queuePageState:state];
}

static void DarlingWebKitLoadEvent(WebKitGTKLoadEvent event, uint32_t tag, const WebKitGTKLoadError *error, void *data)
{
    [(WKWebView *)data _loadEvent:event tag:tag error:error];
}

static int DarlingWebKitRequestPolicy(uint32_t tag, WebKitGTKPolicyInfo action,
    const char *uri, const char *detail, const char *headers, size_t headersLength,
    void *decision, void *data)
{
    (void)decision;
    return [(WKWebView *)data _requestPolicy:action tag:tag URI:uri detail:detail headers:headers length:headersLength];
}

@interface DarlingWebKitTimerTarget : NSObject {
    WKWebView *_webView;
}
@property (nonatomic, assign) WKWebView *webView;
- (void)tick:(NSTimer *)timer;
@end

@implementation DarlingWebKitTimerTarget

@synthesize webView = _webView;

- (void)tick:(NSTimer *)timer
{
    WKWebView *view = [self.webView retain];
    [view _updateWebContent];
    [view release];
}

@end

static uint32_t DarlingWebKitModifiers(NSUInteger flags)
{
    uint32_t modifiers = 0;
    if (flags & NSShiftKeyMask)
        modifiers |= WebKitGTKShift;
    if (flags & NSControlKeyMask)
        modifiers |= WebKitGTKControl;
    if (flags & NSAlternateKeyMask)
        modifiers |= WebKitGTKAlt;
    if (flags & NSCommandKeyMask)
        modifiers |= WebKitGTKMeta;

    return modifiers;
}

static uint32_t DarlingWebKitKeySymbol(uint32_t character)
{
    if (character >= NSF1FunctionKey && character <= NSF35FunctionKey)
        return 0xffbe + character - NSF1FunctionKey;

    switch (character) {
    case 0x08:
    case 0x7f: return 0xff08; // BackSpace
    case 0x09: return 0xff09; // Tab
    case 0x0a:
    case 0x0d: return 0xff0d; // Return
    case 0x03: return 0xff8d; // KP_Enter
    case 0x1b: return 0xff1b; // Escape
    case NSHomeFunctionKey: return 0xff50;
    case NSLeftArrowFunctionKey: return 0xff51;
    case NSUpArrowFunctionKey: return 0xff52;
    case NSRightArrowFunctionKey: return 0xff53;
    case NSDownArrowFunctionKey: return 0xff54;
    case NSPageUpFunctionKey: return 0xff55;
    case NSPageDownFunctionKey: return 0xff56;
    case NSEndFunctionKey: return 0xff57;
    case NSInsertFunctionKey: return 0xff63;
    case NSDeleteFunctionKey: return 0xffff;
    default: return 0;
    }
}

@interface WKWebView (DarlingInspector)
- (void)_showDarlingInspector;
- (void)_hideDarlingInspector;
@end

@interface _WKInspector : NSObject {
@public
    WKWebView *_view;
@private
    NSHashTable *_delegates;
}
- (void)show;
- (void)close;
- (void)setDelegate:(id)delegate;
@end

@implementation _WKInspector

- (void)show { [_view _showDarlingInspector]; }
- (void)close { [_view _hideDarlingInspector]; }
- (void)setDelegate:(id)delegate
{
    if (!_delegates)
        _delegates = [[NSHashTable weakObjectsHashTable] retain];
    [_delegates removeAllObjects];
    if (delegate)
        [_delegates addObject:delegate];
}

- (void)dealloc
{
    [_delegates release];
    [super dealloc];
}

@end

extern NSString *const DarlingWebKitPlatformFeatureChanged;

@interface WKPreferences (DarlingPlatformFeatures)
- (NSDictionary *)_platformFeatures;
@end

@class WKResourceConfiguration;
@class WKSubResourceRequest;
@class WKSubResourceResponse;

@protocol WKResourceInterceptorDelegate <NSObject>
@optional
- (void)webView:(WKWebView *)view decidePolicyForResourceRequest:(WKSubResourceRequest *)resource
    decisionHandler:(void (^)(NSInteger, WKResourceConfiguration *))handler;
- (void)webView:(WKWebView *)view decidePolicyForResourceResponse:(WKSubResourceResponse *)resource
    decisionHandler:(void (^)(NSInteger, WKResourceConfiguration *))handler;
@end

@interface WKSubResourceRequest : NSObject {
    NSURLRequest *_request;
    WKFrameInfo *_sourceFrame;
}
@property (nonatomic, retain) NSURLRequest *request;
@property (nonatomic, retain) WKFrameInfo *sourceFrame;
@end

@implementation WKSubResourceRequest
@synthesize request = _request, sourceFrame = _sourceFrame;
- (BOOL)isCached { return NO; }
- (NSUInteger)frameID { return 0; }
- (NSUInteger)parentFrameID { return 0; }
- (NSInteger)resourceType { return 0; }
- (void)dealloc
{
    [_request release];
    [_sourceFrame release];
    [super dealloc];
}
@end

@interface WKSubResourceResponse : WKSubResourceRequest {
    NSURLResponse *_response;
}
@property (nonatomic, retain) NSURLResponse *response;
@end

@implementation WKSubResourceResponse
@synthesize response = _response;
- (void)dealloc
{
    [_response release];
    [super dealloc];
}
@end

@interface WKWebViewConfiguration (DarlingURLSchemes)
- (NSArray *)_registeredSchemes;
@end

@interface WKWebView (DarlingURLSchemes)
- (void)_startSchemeRequest:(NSString *)uri tag:(uint32_t)tag;
- (void)_finishSchemeRequest:(uint32_t)tag mime:(NSString *)mime data:(NSData *)data;
- (void)_cancelSchemeTasks;
@end

@interface DarlingWebKitSchemeTask : NSObject <WKURLSchemeTask> {
@public
    WKWebView *_view;
    id<WKURLSchemeHandler> _handler;
    uint32_t _tag;
    NSURLRequest *_request;
    NSString *_mime;
    NSMutableData *_data;
}
@end

@implementation DarlingWebKitSchemeTask

@synthesize request = _request;

- (void)didReceiveResponse:(NSURLResponse *)response
{
    if (!_view || _mime)
        return;
    _mime = [([response MIMEType] ?: @"application/octet-stream") copy];
}

- (void)didReceiveData:(NSData *)data
{
    if (!_view || !_mime)
        return;
    if (data.length > WebKitGTKMaxMessageSize - _data.length) {
        [self didFailWithError:nil];
        return;
    }
    [_data appendData:data];
}

- (void)didFinish
{
    WKWebView *view = _view;
    _view = nil;
    [view _finishSchemeRequest:_tag mime:_mime data:_data];
}

- (void)didFailWithError:(NSError *)error
{
    WKWebView *view = _view;
    _view = nil;
    [view _finishSchemeRequest:_tag mime:nil data:nil];
}

- (void)dealloc
{
    [_handler release];
    [_request release];
    [_mime release];
    [_data release];
    [super dealloc];
}
@end

static void DarlingWebKitSchemeRequest(uint32_t tag, const char *uri, void *data)
{
    WKWebView *view = data;
    NSString *url = [NSString stringWithUTF8String:uri];
    dispatch_async(dispatch_get_main_queue(), ^{
        [view _startSchemeRequest:url tag:tag];
    });
}

@implementation WKWebView

static void DarlingWebKitSubresourceDomainsFinished(const void *bytes, size_t length, void *context)
{
    void (^completion)(NSArray<NSString *> *) = context;
    NSString *text = length ? [[[NSString alloc] initWithBytes:bytes length:length
        encoding:NSUTF8StringEncoding] autorelease] : nil;
    NSArray *domains = [text hasSuffix:@"\n"] ?
        [[text substringToIndex:text.length - 1] componentsSeparatedByString:@"\n"] : @[];
    dispatch_async(dispatch_get_main_queue(), ^{ completion(domains); });
    [completion release];
}

- (void)_getLoadedSubresourceDomains:(void (^)(NSArray<NSString *> *))completion
{
    if (_engine)
        WebKitGTKGetSubresourceDomains(_engine, DarlingWebKitSubresourceDomainsFinished,
            [completion copy]);
    else
        completion(nil);
}

- (void)_clearLoadedSubresourceDomains
{
    if (_engine)
        WebKitGTKClearSubresourceDomains(_engine);
}

- (instancetype)initWithFrame:(NSRect)frame
{
    WKWebViewConfiguration *configuration = [[WKWebViewConfiguration alloc] init];
    self = [self initWithFrame:frame configuration:configuration];
    [configuration release];
    return self;
}

- (instancetype)initWithFrame:(NSRect)frame configuration:(WKWebViewConfiguration *)configuration
{
    self = [super initWithFrame:frame];
    if (self) {
        _configuration = configuration ? [configuration copy] : [[WKWebViewConfiguration alloc] init];
        [self _createEngine];
    }
    return self;
}

- (instancetype)initWithCoder:(NSCoder *)coder
{
    self = [super initWithCoder:coder];
    if (self) {
        _configuration = [[WKWebViewConfiguration alloc] init];
        [self _createEngine];
    }
    return self;
}

- (void)_createEngine
{
    _pageZoom = 1.0;
    _textZoom = 1.0;
    _magnification = 1.0;
    _automaticallyAdjustsContentInsets = YES;
    _addsVisitedLinks = YES;
    if (![NSThread isMainThread])
        return;

    NSSize size = self.bounds.size;
    WKWebpagePreferences *preferences = _configuration.defaultWebpagePreferences;
    WKWebsiteDataStore *store = _configuration.websiteDataStore;
    _WKWebsiteDataStoreConfiguration *storage = [store _configuration];
    BOOL ephemeral = store && !store.isPersistent;
    NSURL *dataDirectory = ephemeral ? nil : storage.generalStorageDirectory;
    NSURL *cacheDirectory = ephemeral ? nil : storage.networkCacheDirectory;
    NSURL *hstsDirectory = ephemeral ? nil : storage.hstsStorageDirectory;
    NSString *hostDataPath = dataDirectory.isFileURL ? DarlingWebKitHostURL(dataDirectory).path : nil;
    NSString *hostCachePath = cacheDirectory.isFileURL ? DarlingWebKitHostURL(cacheDirectory).path : nil;
    NSString *hostHSTSPath = hstsDirectory.isFileURL ? DarlingWebKitHostURL(hstsDirectory).path : nil;
    if ((dataDirectory && !hostDataPath.length) || (cacheDirectory && !hostCachePath.length) ||
        (hstsDirectory && !hostHSTSPath.length))
        return;
    _engine = WebKitGTKCreate(size.width, size.height, _configuration.preferences.javaScriptEnabled,
        !preferences || preferences.allowsContentJavaScript, ephemeral,
        hostDataPath.fileSystemRepresentation, hostCachePath.fileSystemRepresentation, hostHSTSPath.fileSystemRepresentation);
    if (!_engine)
        return;

    [_configuration.websiteDataStore _attachEngine:_engine];
    if (_allowsBackForwardNavigationGestures)
        WebKitGTKSetBackForwardNavigationGestures(_engine, YES);

    if (_configuration.userContentController) {
        [[NSNotificationCenter defaultCenter] addObserver:self
            selector:@selector(_userScriptsChanged:) name:DarlingWebKitUserScriptsChanged
            object:_configuration.userContentController];
        [[NSNotificationCenter defaultCenter] addObserver:self
            selector:@selector(_messageHandlersChanged:) name:DarlingWebKitMessageHandlersChanged
            object:_configuration.userContentController];
        [self _messageHandlersChanged:nil];
        [self _userScriptsChanged:nil];
    }
    [[NSNotificationCenter defaultCenter] addObserver:self selector:@selector(_platformFeaturesChanged:)
        name:DarlingWebKitPlatformFeatureChanged object:_configuration.preferences];
    [self _platformFeaturesChanged:nil];
    [self _updateUserAgent];
    [_configuration.preferences addObserver:self forKeyPath:@"minimumFontSize"
        options:NSKeyValueObservingOptionInitial context:&DarlingWebKitPreferencesContext];
    [_configuration.preferences addObserver:self forKeyPath:@"javaScriptEnabled"
        options:0 context:&DarlingWebKitPreferencesContext];
    [_configuration.preferences addObserver:self forKeyPath:@"mediaSourceEnabled"
        options:NSKeyValueObservingOptionInitial context:&DarlingWebKitPreferencesContext];
    [_configuration.preferences addObserver:self forKeyPath:@"fullScreenEnabled"
        options:NSKeyValueObservingOptionInitial context:&DarlingWebKitPreferencesContext];
    [_configuration.preferences addObserver:self forKeyPath:@"developerExtrasEnabled"
        options:NSKeyValueObservingOptionInitial context:&DarlingWebKitPreferencesContext];
    [_configuration.preferences addObserver:self forKeyPath:@"storageBlockingPolicy"
        options:NSKeyValueObservingOptionInitial context:&DarlingWebKitPreferencesContext];
    [_configuration.preferences addObserver:self forKeyPath:@"mediaStreamEnabled"
        options:0 context:&DarlingWebKitPreferencesContext];
    [_configuration.preferences addObserver:self forKeyPath:@"mediaDevicesEnabled"
        options:NSKeyValueObservingOptionInitial context:&DarlingWebKitPreferencesContext];
    [_configuration.preferences addObserver:self forKeyPath:@"compositingIndicatorsVisible"
        options:NSKeyValueObservingOptionInitial context:&DarlingWebKitPreferencesContext];
    WebKitGTKObserveState(_engine, DarlingWebKitPageState, self);
    WebKitGTKObserveHistory(_engine, DarlingWebKitHistoryChanged, self.backForwardList);
    WebKitGTKObserveLoads(_engine, DarlingWebKitLoadEvent, self);
    WebKitGTKObserveMessages(_engine, DarlingWebKitPageMessage, self);
    WebKitGTKObserveDialogs(_engine, DarlingWebKitDialog, self);
    WebKitGTKObservePolicy(_engine, DarlingWebKitRequestPolicy, self);
    WebKitGTKObserveSchemes(_engine, DarlingWebKitSchemeRequest, self);
    for (NSString *scheme in [_configuration _registeredSchemes])
        WebKitGTKRegisterURLScheme(_engine, scheme.UTF8String);
    DarlingWebKitTimerTarget *target = [[DarlingWebKitTimerTarget alloc] init];
    target.webView = self;
    _webTimer = [[NSTimer timerWithTimeInterval:1.0 / 30.0 target:target
        selector:@selector(tick:) userInfo:nil repeats:YES] retain];
    [target release];
    [[NSRunLoop mainRunLoop] addTimer:_webTimer forMode:NSRunLoopCommonModes];
}

- (void)_platformFeaturesChanged:(NSNotification *)notification
{
    NSDictionary *features = notification ? notification.userInfo : [_configuration.preferences _platformFeatures];
    void (^apply)(void) = ^{
        if (!_engine)
            return;
        for (NSString *identifier in features) {
            id value = features[identifier];
            if ([identifier isEqualToString:@"StandardFontFamily"] ||
                [identifier isEqualToString:@"FixedPitchFontFamily"]) {
                WebKitGTKSetFontFamily(_engine, [value UTF8String],
                    [identifier isEqualToString:@"FixedPitchFontFamily"]);
            } else if ([identifier isEqualToString:@"DefaultFontSize"] ||
                       [identifier isEqualToString:@"DefaultFixedPitchFontSize"]) {
                WebKitGTKSetDefaultFontSize(_engine, [value unsignedIntValue],
                    [identifier isEqualToString:@"DefaultFixedPitchFontSize"]);
            } else {
                WebKitGTKSetPlatformFeature(_engine, identifier.UTF8String, [value boolValue]);
            }
        }
    };
    if ([NSThread isMainThread])
        apply();
    else
        dispatch_async(dispatch_get_main_queue(), apply);
}

- (void)_startSchemeRequest:(NSString *)uri tag:(uint32_t)tag
{
    NSURL *url = uri ? [NSURL URLWithString:uri] : nil;
    id<WKURLSchemeHandler> handler = [_configuration urlSchemeHandlerForURLScheme:url.scheme];
    if (!_engine || !handler) {
        if (_engine)
            WebKitGTKReplyToScheme(_engine, tag, NULL, NULL, 0);
        return;
    }

    if (!_schemeTasks)
        _schemeTasks = [[NSMutableDictionary alloc] init];
    DarlingWebKitSchemeTask *task = [[DarlingWebKitSchemeTask alloc] init];
    task->_view = self;
    task->_handler = [handler retain];
    task->_tag = tag;
    task->_request = [[NSURLRequest alloc] initWithURL:url];
    task->_data = [[NSMutableData alloc] init];
    _schemeTasks[@(tag)] = task;
    [handler webView:self startURLSchemeTask:task];
    [task release];
}

- (void)_finishSchemeRequest:(uint32_t)tag mime:(NSString *)mime data:(NSData *)data
{
    if (_engine)
        WebKitGTKReplyToScheme(_engine, tag, mime.UTF8String, data.bytes, data.length);
    [_schemeTasks removeObjectForKey:@(tag)];
}

- (void)_cancelSchemeTasks
{
    NSArray *tasks = [_schemeTasks allValues];
    [_schemeTasks removeAllObjects];
    for (DarlingWebKitSchemeTask *task in tasks) {
        task->_view = nil;
        if (_engine)
            WebKitGTKReplyToScheme(_engine, task->_tag, NULL, NULL, 0);
        [task->_handler webView:self stopURLSchemeTask:task];
    }
}

- (void)_destroyPage
{
    WebKitGTKView *engine = _engine;
    if (!engine)
        return;
    _engine = NULL;

    NSNotificationCenter *center = [NSNotificationCenter defaultCenter];
    [center removeObserver:self name:DarlingWebKitPlatformFeatureChanged object:nil];
    [center removeObserver:self name:DarlingWebKitUserScriptsChanged object:nil];
    [center removeObserver:self name:DarlingWebKitMessageHandlersChanged object:nil];

    [_webTimer invalidate];
    [_webTimer release];
    _webTimer = nil;

    [_configuration.preferences removeObserver:self forKeyPath:@"minimumFontSize"
        context:&DarlingWebKitPreferencesContext];
    [_configuration.preferences removeObserver:self forKeyPath:@"javaScriptEnabled"
        context:&DarlingWebKitPreferencesContext];
    [_configuration.preferences removeObserver:self forKeyPath:@"mediaSourceEnabled"
        context:&DarlingWebKitPreferencesContext];
    [_configuration.preferences removeObserver:self forKeyPath:@"fullScreenEnabled"
        context:&DarlingWebKitPreferencesContext];
    [_configuration.preferences removeObserver:self forKeyPath:@"developerExtrasEnabled"
        context:&DarlingWebKitPreferencesContext];
    [_configuration.preferences removeObserver:self forKeyPath:@"storageBlockingPolicy"
        context:&DarlingWebKitPreferencesContext];
    [_configuration.preferences removeObserver:self forKeyPath:@"mediaStreamEnabled"
        context:&DarlingWebKitPreferencesContext];
    [_configuration.preferences removeObserver:self forKeyPath:@"mediaDevicesEnabled"
        context:&DarlingWebKitPreferencesContext];
    [_configuration.preferences removeObserver:self forKeyPath:@"compositingIndicatorsVisible"
        context:&DarlingWebKitPreferencesContext];
    [_configuration.websiteDataStore _detachEngine:engine];
    @try {
        [self _cancelSchemeTasks];
    } @finally {
        WebKitGTKDestroy(engine);
    }
}

- (void)_close
{
    if (!_engine || _closeScheduled)
        return;
    _closeScheduled = YES;

    // A policy, navigation or script callback can close its own page while the
    // backend is still dispatching the callback.
    dispatch_async(dispatch_get_main_queue(), ^{
        if (!_pagePollDepth)
            [self _destroyPage];
    });
}

- (void)_pollPageIncludingFrame:(BOOL)includeFrame
{
    if (!_engine)
        return;
    ++_pagePollDepth;
    @try {
        WebKitGTKPoll(_engine, includeFrame);
    } @finally {
        if (--_pagePollDepth == 0 && _closeScheduled)
            [self _destroyPage];
    }
}

- (void)dealloc
{
    [self _destroyPage];
    [_schemeTasks release];
    [_remoteObjectRegistry release];
    [_resourceInterceptorDelegates release];
    [_privateDelegates release];
    if (_darlingInspector) {
        _darlingInspector->_view = nil;
        [_darlingInspector release];
    }
    [_webImage release];
    [_sampledPageTopColor release];
    [_underPageBackgroundColorOverride release];
    [_backgroundColor release];
    [_themeColor release];
    [_configuration release];
    [_customUserAgent release];
    [_pageURL release];
    [_pageTitle release];
    [_navigationDelegates release];
    [_UIDelegates release];
    [_textManipulationDelegates release];
    [_textManipulationTargets release];
    [_navigations release];
    [_pageNavigation release];
    [_backForwardList release];
    [super dealloc];
}

- (void)observeValueForKeyPath:(NSString *)keyPath ofObject:(id)object
    change:(NSDictionary *)change context:(void *)context
{
    if (context != &DarlingWebKitPreferencesContext) {
        [super observeValueForKeyPath:keyPath ofObject:object change:change context:context];
        return;
    }

    BOOL updateFontSize = [keyPath isEqualToString:@"minimumFontSize"];
    void (^update)(void) = ^{
        if (updateFontSize)
            [self _updateMinimumFontSize];
        else if (_engine && [keyPath isEqualToString:@"developerExtrasEnabled"])
            [self _updateInspectorAvailability];
        else if (_engine && [keyPath isEqualToString:@"storageBlockingPolicy"])
            WebKitGTKSetStorageBlockingPolicy(_engine, (unsigned)_configuration.preferences.storageBlockingPolicy);
        else if (_engine && [keyPath isEqualToString:@"mediaSourceEnabled"])
            WebKitGTKSetMediaSourceEnabled(_engine, _configuration.preferences.mediaSourceEnabled);
        else if (_engine && [keyPath isEqualToString:@"fullScreenEnabled"])
            WebKitGTKSetFullScreenEnabled(_engine, _configuration.preferences.fullScreenEnabled);
        else if (_engine && ([keyPath isEqualToString:@"mediaDevicesEnabled"] ||
            [keyPath isEqualToString:@"mediaStreamEnabled"]))
            WebKitGTKSetMediaDevicesEnabled(_engine, _configuration.preferences.mediaDevicesEnabled &&
                _configuration.preferences.mediaStreamEnabled);
        else if (_engine && [keyPath isEqualToString:@"compositingIndicatorsVisible"])
            WebKitGTKSetCompositingIndicators(_engine, _configuration.preferences.compositingIndicatorsVisible);
        else if (_engine)
            WebKitGTKSetJavaScriptEnabled(_engine, _configuration.preferences.javaScriptEnabled);
    };
    if ([NSThread isMainThread])
        update();
    else
        dispatch_async(dispatch_get_main_queue(), update);
}

- (void)_updateMinimumFontSize
{
    /* GTK accepts an integer pixel size. Round up to respect the minimum. */
    if (_engine)
        WebKitGTKSetMinimumFontSize(_engine, (uint32_t)ceil(_configuration.preferences.minimumFontSize));
}

static BOOL validUserAgent(NSString *value)
{
    if (!value)
        return YES;
    NSData *bytes = [value dataUsingEncoding:NSASCIIStringEncoding];
    if (!bytes)
        return NO;
    const unsigned char *characters = bytes.bytes;
    for (NSUInteger i = 0; i < bytes.length; ++i) {
        if (characters[i] < 0x20 || characters[i] >= 0x7f)
            return NO;
    }
    return YES;
}

- (void)_updateUserAgent
{
    NSString *applicationName = _configuration.applicationNameForUserAgent;
    if (_engine)
        WebKitGTKSetUserAgent(_engine, _customUserAgent.UTF8String,
            validUserAgent(applicationName) ? applicationName.UTF8String : NULL);
}

- (void)_setApplicationNameForUserAgent:(NSString *)applicationName
{
    _configuration.applicationNameForUserAgent = applicationName;
    [self _updateUserAgent];
}

- (NSString *)customUserAgent
{
    return _customUserAgent;
}

- (void)setCustomUserAgent:(NSString *)value
{
    if (!validUserAgent(value))
        [NSException raise:NSInvalidArgumentException format:@"Invalid user agent"];
    NSString *copy = [value copy];
    [_customUserAgent release];
    _customUserAgent = copy;
    [self _updateUserAgent];
}

- (BOOL)isInspectable
{
    return _inspectable;
}

- (void)setInspectable:(BOOL)inspectable
{
    if (_inspectable == inspectable)
        return;
    _inspectable = inspectable;
    [self _updateInspectorAvailability];
}

- (BOOL)_inspectorIsAvailable
{
    return _inspectable || _configuration.preferences.developerExtrasEnabled;
}

- (void)_updateInspectorAvailability
{
    if (_engine)
        WebKitGTKSetInspectable(_engine, [self _inspectorIsAvailable]);
}

- (CGFloat)pageZoom
{
    return _pageZoom;
}

- (BOOL)allowsBackForwardNavigationGestures
{
    return _allowsBackForwardNavigationGestures;
}

- (void)setAllowsBackForwardNavigationGestures:(BOOL)allowed
{
    if (_allowsBackForwardNavigationGestures == allowed)
        return;
    _allowsBackForwardNavigationGestures = allowed;
    if (_engine)
        WebKitGTKSetBackForwardNavigationGestures(_engine, allowed);
}

- (void)setPageZoom:(CGFloat)zoom
{
    if (!isfinite(zoom) || zoom <= 0)
        [NSException raise:NSInvalidArgumentException format:@"Page zoom must be finite and positive"];
    if (zoom == _pageZoom)
        return;
    _pageZoom = zoom;
    if (_engine)
        WebKitGTKSetZoom(_engine, zoom * _magnification, 0);
}

- (CGFloat)_pageZoomFactor
{
    return [self pageZoom];
}

- (void)_setPageZoomFactor:(CGFloat)zoom
{
    [self setPageZoom:zoom];
}

- (CGFloat)_textZoomFactor
{
    return _textZoom;
}

- (void)_setTextZoomFactor:(CGFloat)zoom
{
    if (!isfinite(zoom) || zoom <= 0)
        [NSException raise:NSInvalidArgumentException format:@"Text zoom must be finite and positive"];
    if (zoom == _textZoom)
        return;
    _textZoom = zoom;
    if (_engine) {
        BOOL textOnly = zoom != 1;
        WebKitGTKSetZoom(_engine, textOnly ? zoom : _pageZoom * _magnification, textOnly);
    }
}

- (CGFloat)magnification
{
    return _magnification;
}

- (void)setMagnification:(CGFloat)magnification
{
    if (!isfinite(magnification) || magnification <= 0)
        [NSException raise:NSInvalidArgumentException format:@"Magnification must be finite and positive"];
    if (_magnification == magnification)
        return;
    _magnification = magnification;
    if (_engine)
        WebKitGTKSetZoom(_engine, _pageZoom * magnification, 0);
}

- (BOOL)_setLegacyTextEncodingName:(NSString *)name
{
    if (!_engine)
        return NO;
    NSData *bytes = [name dataUsingEncoding:NSUTF8StringEncoding];
    if (name && (!bytes.length || bytes.length >= WebKitGTKMaxMessageSize || memchr(bytes.bytes, 0, bytes.length)))
        return NO;
    return WebKitGTKSetCustomCharset(_engine, name.UTF8String);
}

- (void)_setLegacyEditable:(BOOL)editable
{
    if (_engine)
        WebKitGTKSetEditable(_engine, editable);
}

- (void)_setLegacyDrawsBackground:(BOOL)drawsBackground
{
    if (_engine)
        WebKitGTKSetDrawsBackground(_engine, drawsBackground);
}

- (void)_setDrawsBackground:(BOOL)drawsBackground
{
    [self _setLegacyDrawsBackground:drawsBackground];
}

- (void)_setObservedRenderingProgressEvents:(NSUInteger)events
{
    _observedRenderingProgressEvents = events;
}

- (void)_setLegacyTextZoom:(CGFloat)zoom
{
    if (_engine)
        WebKitGTKSetZoom(_engine, zoom, 1);
}

- (WKWebViewConfiguration *)configuration
{
    return [[_configuration copy] autorelease];
}

- (void)setFrameSize:(NSSize)size
{
    [super setFrameSize:size];
    [self _resizeContentViewport];
}

- (NSRect)_contentViewport
{
    NSRect bounds = self.bounds;
    CGFloat top = _topContentInset;
    if (_automaticallyAdjustsContentInsets)
        top += self.safeAreaInsets.top;
    top = MIN(NSHeight(bounds), MAX(0, top));
    bounds.size.height -= top;
    if (self.isFlipped)
        bounds.origin.y += top;
    return bounds;
}

- (void)_resizeContentViewport
{
    if (_engine) {
        NSSize viewport = [self _contentViewport].size;
        WebKitGTKResize(_engine, MAX(1, viewport.width), MAX(1, viewport.height));
    }
    [self setNeedsDisplay:YES];
}

- (BOOL)acceptsFirstResponder
{
    return YES;
}

- (void)viewDidMoveToWindow
{
    [super viewDidMoveToWindow];
    if (_engine)
        [self.window setAcceptsMouseMovedEvents:YES];
}

- (void)_sendPointerEvent:(NSEvent *)event kind:(uint32_t)kind button:(NSUInteger)button pressed:(BOOL)pressed
{
    if (!_engine || button > 5)
        return;
    if (pressed)
        [self.window makeFirstResponder:self];

    NSPoint point = [self convertPoint:event.locationInWindow fromView:nil];
    NSRect bounds = [self _contentViewport];
    WebKitGTKPointerEvent input = {
        .x = point.x - NSMinX(bounds),
        .y = self.isFlipped ? point.y - NSMinY(bounds) : NSMaxY(bounds) - point.y,
        .kind = kind,
        .deltaX = kind == WebKitGTKPointerScroll ? -event.deltaX : 0,
        .deltaY = kind == WebKitGTKPointerScroll ? -event.deltaY : 0,
        .button = button,
        .pressed = pressed,
        .modifiers = DarlingWebKitModifiers(event.modifierFlags),
        .clickCount = kind == WebKitGTKPointerButton ? event.clickCount : 0,
    };
    WebKitGTKSendPointer(_engine, &input);
}

- (BOOL)_sendKey:(NSEvent *)event pressed:(BOOL)pressed
{
    if (!_engine)
        return NO;

    NSUInteger flags = event.modifierFlags;
    NSString *characters = event.characters;
    if ((flags & (NSControlKeyMask | NSCommandKeyMask)) || !characters.length)
        characters = event.charactersIgnoringModifiers;

    NSData *encoded = [characters dataUsingEncoding:NSUTF32LittleEndianStringEncoding];
    uint32_t scalar = 0;
    if (encoded.length != sizeof(scalar))
        return NO;
    [encoded getBytes:&scalar length:sizeof(scalar)];
    uint32_t symbol = DarlingWebKitKeySymbol(scalar);
    if (!symbol && (scalar < 0x20 || (flags & NSFunctionKeyMask)))
        return NO;

    WebKitGTKKeyEvent input = {
        .keySymbol = symbol,
        .codePoint = scalar,
        .modifiers = DarlingWebKitModifiers(flags),
        .pressed = pressed,
    };
    WebKitGTKSendKey(_engine, &input);
    return YES;
}

- (_WKInspector *)_inspector
{
    if (!_darlingInspector) {
        _darlingInspector = [[_WKInspector alloc] init];
        _darlingInspector->_view = self;
    }
    return _darlingInspector;
}

- (void)_setIconLoadingDelegate:(id)delegate
{
    [self _setPrivateDelegate:delegate forKey:@"iconLoading"];
}

- (void)_setFullscreenDelegate:(id)delegate
{
    [self _setPrivateDelegate:delegate forKey:@"fullscreen"];
}

- (void)_setResourceLoadDelegate:(id)delegate
{
    [self _setPrivateDelegate:delegate forKey:@"resourceLoad"];
}

- (void)_setPrivateDelegate:(id)delegate forKey:(NSString *)key
{
    if (!_privateDelegates)
        _privateDelegates = [[NSMapTable strongToWeakObjectsMapTable] retain];
    if (delegate)
        [_privateDelegates setObject:delegate forKey:key];
    else
        [_privateDelegates removeObjectForKey:key];
}

- (void)reloadErrorPageOnReconnect
{
    if (_lastNavigationFailed && !self.loading)
        [self reload];
}

- (const struct OpaqueWKPage *)_pageRefForTransitionToWKWebView
{
    // A GTK-backed view has no WebKit2 C API page or injected bundle.
    return NULL;
}

- (void)_showDarlingInspector
{
    if (_engine && [self _inspectorIsAvailable])
        WebKitGTKShowInspector(_engine);
}

- (void)_hideDarlingInspector
{
    if (_engine && [self _inspectorIsAvailable])
        WebKitGTKHideInspector(_engine);
}

- (BOOL)performKeyEquivalent:(NSEvent *)event
{
    NSUInteger modifiers = event.modifierFlags & NSDeviceIndependentModifierFlagsMask;
    if (_engine && [self _inspectorIsAvailable] && self.window.firstResponder == self
        && modifiers == (NSCommandKeyMask | NSAlternateKeyMask)
        && [[event.charactersIgnoringModifiers lowercaseString] isEqualToString:@"i"]) {
        [[self _inspector] show];
        return YES;
    }
    return [super performKeyEquivalent:event];
}

- (void)keyDown:(NSEvent *)event
{
    if (![self _sendKey:event pressed:YES])
        [super keyDown:event];
}

- (void)keyUp:(NSEvent *)event
{
    if (![self _sendKey:event pressed:NO])
        [super keyUp:event];
}

- (void)mouseDown:(NSEvent *)event
{
    [self _sendPointerEvent:event kind:WebKitGTKPointerButton button:1 pressed:YES];
}

- (void)mouseUp:(NSEvent *)event
{
    [self _sendPointerEvent:event kind:WebKitGTKPointerButton button:1 pressed:NO];
}

- (void)rightMouseDown:(NSEvent *)event
{
    [self _sendPointerEvent:event kind:WebKitGTKPointerButton button:3 pressed:YES];
}

- (void)rightMouseUp:(NSEvent *)event
{
    [self _sendPointerEvent:event kind:WebKitGTKPointerButton button:3 pressed:NO];
}

- (void)otherMouseDown:(NSEvent *)event
{
    NSUInteger button = event.buttonNumber == 2 ? 2 : event.buttonNumber + 1;
    [self _sendPointerEvent:event kind:WebKitGTKPointerButton button:button pressed:YES];
}

- (void)otherMouseUp:(NSEvent *)event
{
    NSUInteger button = event.buttonNumber == 2 ? 2 : event.buttonNumber + 1;
    [self _sendPointerEvent:event kind:WebKitGTKPointerButton button:button pressed:NO];
}

- (void)mouseMoved:(NSEvent *)event
{
    [self _sendPointerEvent:event kind:WebKitGTKPointerMotion button:0 pressed:NO];
}

- (void)mouseDragged:(NSEvent *)event
{
    [self mouseMoved:event];
}

- (void)rightMouseDragged:(NSEvent *)event
{
    [self mouseMoved:event];
}

- (void)otherMouseDragged:(NSEvent *)event
{
    [self mouseMoved:event];
}

- (void)scrollWheel:(NSEvent *)event
{
    [self _sendPointerEvent:event kind:WebKitGTKPointerScroll button:0 pressed:NO];
}

- (void)_messageHandlersChanged:(NSNotification *)notification
{
    NSMutableData *names = [NSMutableData data];
    WKUserContentController *controller = _configuration.userContentController;
    for (NSString *name in [controller _messageHandlerNames]) {
        const char *bytes = name.UTF8String;
        const char *world = [controller _messageHandlerWorldForName:name].UTF8String;
        size_t length = strlen(bytes) + 1;
        size_t worldLength = strlen(world) + 1;
        if (1 + length + worldLength > WebKitGTKMaxMessageSize - names.length)
            return;
        const char mode = [controller _messageHandlerExpectsReply:name] ? '1' : '0';
        [names appendBytes:&mode length:1];
        [names appendBytes:bytes length:length];
        [names appendBytes:world length:worldLength];
    }
    WebKitGTKSetMessageHandlers(_engine, names.bytes, names.length);
}

- (id <WKUIDelegate>)UIDelegate
{
    return [_UIDelegates anyObject];
}

- (void)setUIDelegate:(id <WKUIDelegate>)delegate
{
    if (!_UIDelegates)
        _UIDelegates = [[NSHashTable weakObjectsHashTable] retain];
    [_UIDelegates removeAllObjects];
    if (delegate)
        [_UIDelegates addObject:delegate];
}

- (void)_receiveDialog:(uint32_t)kind tag:(uint32_t)tag message:(const char *)bytes defaultText:(const char *)text
{
    NSString *message = [NSString stringWithUTF8String:bytes] ?: @"";
    NSString *defaultText = [NSString stringWithUTF8String:text] ?: @"";
    dispatch_async(dispatch_get_main_queue(), ^{
        id <WKUIDelegate> delegate = self.UIDelegate;
        __block BOOL replied = NO;
        void (^reply)(BOOL, NSString *) = ^(BOOL accepted, NSString *value) {
            NSString *copy = [value copy];
            dispatch_async(dispatch_get_main_queue(), ^{
                if (!replied) {
                    replied = YES;
                    WebKitGTKReplyToDialog(_engine, tag, accepted, copy.UTF8String ?: "");
                }
            });
            [copy release];
        };

        switch (kind) {
        case WebKitGTKAlert:
            if ([delegate respondsToSelector:@selector(webView:runJavaScriptAlertPanelWithMessage:initiatedByFrame:completionHandler:)]) {
                [delegate webView:self runJavaScriptAlertPanelWithMessage:message initiatedByFrame:nil
                    completionHandler:^{ reply(YES, nil); }];
                return;
            }
            break;
        case WebKitGTKConfirm:
            if ([delegate respondsToSelector:@selector(webView:runJavaScriptConfirmPanelWithMessage:initiatedByFrame:completionHandler:)]) {
                [delegate webView:self runJavaScriptConfirmPanelWithMessage:message initiatedByFrame:nil
                    completionHandler:^(BOOL confirmed) { reply(confirmed, nil); }];
                return;
            }
            break;
        case WebKitGTKPrompt:
            if ([delegate respondsToSelector:@selector(webView:runJavaScriptTextInputPanelWithPrompt:defaultText:initiatedByFrame:completionHandler:)]) {
                [delegate webView:self runJavaScriptTextInputPanelWithPrompt:message defaultText:defaultText
                    initiatedByFrame:nil completionHandler:^(NSString *value) { reply(value != nil, value); }];
                return;
            }
            break;
        }
        reply(kind == WebKitGTKAlert || kind == WebKitGTKBeforeUnload, nil);
    });
}

- (void)_sendScriptMessageReply:(id)reply error:(NSString *)error tag:(uint32_t)tag
{
    if (error) {
        WebKitGTKReplyToMessage(_engine, tag, error.UTF8String ?: "Script message rejected", 1);
        return;
    }

    /* Wrap fragments because Foundation's JSON writer accepts arrays and dictionaries. */
    NSArray *wrapper = @[reply ?: [NSNull null]];
    NSData *data = [NSJSONSerialization isValidJSONObject:wrapper]
        ? [NSJSONSerialization dataWithJSONObject:wrapper options:0 error:NULL] : nil;
    if (data.length < 2) {
        WebKitGTKReplyToMessage(_engine, tag, "Script message reply is not JSON-serializable", 1);
        return;
    }

    NSString *value = [[[NSString alloc] initWithBytes:(const char *)data.bytes + 1
        length:data.length - 2 encoding:NSUTF8StringEncoding] autorelease];
    WebKitGTKReplyToMessage(_engine, tag, value.UTF8String ?: "null", 0);
}

- (void)_receivePageMessage:(const char *)name world:(const char *)world JSON:(const char *)json tag:(uint32_t)tag
{
    NSString *key = [NSString stringWithUTF8String:name];
    NSString *worldName = [NSString stringWithUTF8String:world];
    NSData *bytes = [NSData dataWithBytes:json length:strlen(json)];
    id body = [NSJSONSerialization JSONObjectWithData:bytes options:NSJSONReadingAllowFragments error:NULL];
    if (!key || !worldName || !body) {
        if (tag)
            WebKitGTKReplyToMessage(_engine, tag, "Invalid script message", 1);
        return;
    }

    dispatch_async(dispatch_get_main_queue(), ^{
        WKUserContentController *controller = _configuration.userContentController;
        WKContentWorld *contentWorld = nil;
        id handler = [controller _messageHandlerForName:key world:worldName withReply:tag != 0
            contentWorld:&contentWorld];
        if (!handler) {
            if (tag)
                WebKitGTKReplyToMessage(_engine, tag, "Script message handler was removed", 1);
            return;
        }
        WKScriptMessage *message = [[[WKScriptMessage alloc] _initWithName:key body:body
            webView:self world:contentWorld] autorelease];
        if (!tag) {
            [(id<WKScriptMessageHandler>)handler userContentController:controller didReceiveScriptMessage:message];
        } else {
            __block BOOL replied = NO;
            [(id<WKScriptMessageHandlerWithReply>)handler userContentController:controller didReceiveScriptMessage:message
                replyHandler:^(id value, NSString *error) {
                    dispatch_async(dispatch_get_main_queue(), ^{
                        if (replied)
                            return;
                        replied = YES;
                        [self _sendScriptMessageReply:value error:error tag:tag];
                    });
                }];
        }
    });
}

- (void)_userScriptsChanged:(NSNotification *)notification
{
    NSMutableData *payload = [NSMutableData data];
    const char terminator = 0;
    for (WKUserScript *script in _configuration.userContentController.userScripts) {
        // The GTK API registers scripts for automatic execution only.
        if ([script _isDeferred])
            continue;
        NSData *include = [script _includePatterns];
        NSData *exclude = [script _excludePatterns];
        NSData *source = [script.source dataUsingEncoding:NSUTF8StringEncoding];
        const char *world = [[script _contentWorld] _engineName].UTF8String;
        size_t worldLength = world ? strlen(world) + 1 : 0;
        if (!source || source.length >= WebKitGTKMaxMessageSize || worldLength > WebKitGTKMaxMessageSize
            || include.length > WebKitGTKMaxMessageSize || exclude.length > WebKitGTKMaxMessageSize
            || payload.length + sizeof(WebKitGTKUserScriptInfo) + source.length + 1 + worldLength
                + include.length + exclude.length > WebKitGTKMaxMessageSize)
            return;
        WebKitGTKUserScriptInfo info = {
            .sourceLength = source.length + 1,
            .worldLength = worldLength,
            .atDocumentEnd = script.injectionTime == WKUserScriptInjectionTimeAtDocumentEnd,
            .mainFrameOnly = script.isForMainFrameOnly,
            .includeLength = include.length,
            .excludeLength = exclude.length,
        };
        [payload appendBytes:&info length:sizeof(info)];
        [payload appendData:source];
        [payload appendBytes:&terminator length:1];
        if (worldLength)
            [payload appendBytes:world length:worldLength];
        if (include.length)
            [payload appendData:include];
        if (exclude.length)
            [payload appendData:exclude];
    }
    WebKitGTKSetUserScripts(_engine, payload.bytes, payload.length);
}

static CGFloat topColorDistance(const uint8_t *first, const uint8_t *second)
{
    CGFloat r = first[0] - second[0];
    CGFloat g = first[1] - second[1];
    CGFloat b = first[2] - second[2];
    return sqrt(r * r + g * g + b * b) * (100.0 / (255.0 * sqrt(3.0)));
}

static NSColor *sampleTopRows(const uint8_t *bytes, size_t rowBytes, size_t width,
    size_t lowerRow, CGFloat maxDifference)
{
    unsigned red = 0, green = 0, blue = 0;
    for (size_t i = 0; i < 5; ++i) {
        size_t offset = ((width - 1) * i / 4) * 4;
        const uint8_t *color = bytes + offset;
        if (color[3] != 255 || topColorDistance(bytes, color) > maxDifference)
            return nil;
        if (lowerRow && (i == 0 || i == 4)) {
            const uint8_t *lower = bytes + rowBytes * lowerRow + offset;
            if (lower[3] != 255 || topColorDistance(color, lower) > maxDifference)
                return nil;
        }
        red += color[0];
        green += color[1];
        blue += color[2];
    }
    return [NSColor colorWithCalibratedRed:red / 1275.0 green:green / 1275.0
        blue:blue / 1275.0 alpha:1];
}

static NSColor *samplePageTopColor(NSData *data, CGFloat minimumHeight, CGFloat maxDifference)
{
    if (!isfinite(maxDifference) || maxDifference <= 0 || !isfinite(minimumHeight))
        return nil;
    NSBitmapImageRep *bitmap = [NSBitmapImageRep imageRepWithData:data];
    CGImageRef image = [bitmap CGImage];
    if (!image || CGImageGetBitsPerPixel(image) != 32 ||
        CGImageGetBitmapInfo(image) != (kCGImageAlphaPremultipliedLast | kCGBitmapByteOrder32Big))
        return nil;
    size_t width = CGImageGetWidth(image);
    size_t height = CGImageGetHeight(image);
    size_t rowBytes = CGImageGetBytesPerRow(image);
    if (!width || !height || minimumHeight > height || width > rowBytes / 4)
        return nil;
    size_t lowerRow = minimumHeight > 1 ? (size_t)ceil(minimumHeight) - 1 : 0;

    CFDataRef pixels = CGDataProviderCopyData(CGImageGetDataProvider(image));
    if (!pixels)
        return nil;
    NSColor *color = nil;
    if (lowerRow < (size_t)CFDataGetLength(pixels) / rowBytes)
        color = sampleTopRows(CFDataGetBytePtr(pixels), rowBytes, width, lowerRow, maxDifference);
    CFRelease(pixels);
    return color;
}

- (NSColor *)_sampledPageTopColor
{
    return _sampledPageTopColor;
}

- (NSColor *)themeColor
{
    return _themeColor;
}

- (NSColor *)underPageBackgroundColor
{
    return _underPageBackgroundColorOverride ?: _sampledPageTopColor ?: _backgroundColor ?: [NSColor whiteColor];
}

- (NSColor *)_backgroundColor
{
    return _backgroundColor;
}

- (void)_setBackgroundColor:(NSColor *)color
{
    NSColor *copy = [color copy];
    [_backgroundColor release];
    _backgroundColor = copy;
    [self setNeedsDisplay:YES];
}

- (NSInteger)_overlayScrollbarStyle
{
    return _overlayScrollbarStyle;
}

- (void)_setOverlayScrollbarStyle:(NSInteger)style
{
    _overlayScrollbarStyle = style;
}

- (CGFloat)_topContentInset
{
    return _topContentInset;
}

- (void)_setTopContentInset:(CGFloat)inset
{
    inset = isfinite(inset) ? MAX(0, inset) : 0;
    if (_topContentInset == inset)
        return;
    _topContentInset = inset;
    [self _resizeContentViewport];
}

- (BOOL)_automaticallyAdjustsContentInsets
{
    return _automaticallyAdjustsContentInsets;
}

- (void)_setAutomaticallyAdjustsContentInsets:(BOOL)adjusts
{
    if (_automaticallyAdjustsContentInsets == adjusts)
        return;
    _automaticallyAdjustsContentInsets = adjusts;
    [self _resizeContentViewport];
}

- (void)setAdditionalSafeAreaInsets:(NSEdgeInsets)insets
{
    [super setAdditionalSafeAreaInsets:insets];
    if (_automaticallyAdjustsContentInsets)
        [self _resizeContentViewport];
}

- (BOOL)_usePlatformFindUI
{
    return _usePlatformFindUI;
}

- (void)_setUsePlatformFindUI:(BOOL)usePlatformFindUI
{
    _usePlatformFindUI = usePlatformFindUI;
}

- (void)setUnderPageBackgroundColor:(NSColor *)color
{
    NSColor *copy = [color copy];
    [_underPageBackgroundColorOverride release];
    _underPageBackgroundColorOverride = copy;
    [self setNeedsDisplay:YES];
}

- (void)_setThemeColor:(NSColor *)color
{
    if (_themeColor == color || [_themeColor isEqual:color])
        return;
    [self willChangeValueForKey:@"themeColor"];
    [color retain];
    [_themeColor release];
    _themeColor = color;
    [self didChangeValueForKey:@"themeColor"];
}

- (void)_updateThemeColor
{
    NSUInteger generation = _themeColorGeneration;
    NSString *script = @"(() => {"
        "for (const tag of document.querySelectorAll('meta[name=theme-color i]')) {"
        "  if (tag.media && !matchMedia(tag.media).matches) continue;"
        "  const color = tag.content;"
        "  if (!CSS.supports('color', color)) continue;"
        "  const canvas = document.createElement('canvas');"
        "  canvas.width = canvas.height = 1;"
        "  const context = canvas.getContext('2d');"
        "  context.fillStyle = color; context.fillRect(0, 0, 1, 1);"
        "  return Array.from(context.getImageData(0, 0, 1, 1).data);"
        "}"
        "return null; })()";
    [self evaluateJavaScript:script inFrame:nil
        inContentWorld:[WKContentWorld worldWithName:@"DarlingThemeColor"]
        completionHandler:^(id result, NSError *error) {
        if (generation != _themeColorGeneration || error ||
            ![result isKindOfClass:[NSArray class]] || [result count] != 4)
            return;
        NSArray *rgba = result;
        for (id channel in rgba) {
            if (![channel isKindOfClass:[NSNumber class]])
                return;
        }
        [self _setThemeColor:[NSColor colorWithSRGBRed:[rgba[0] doubleValue] / 255
            green:[rgba[1] doubleValue] / 255 blue:[rgba[2] doubleValue] / 255
            alpha:[rgba[3] doubleValue] / 255]];
    }];
}

- (void)_updateSampledPageTopColor:(NSData *)data
{
    NSColor *color = samplePageTopColor(data, _configuration._sampledPageTopColorMinHeight,
        _configuration._sampledPageTopColorMaxDifference);
    if (color == _sampledPageTopColor || [color isEqual:_sampledPageTopColor])
        return;
    [self willChangeValueForKey:@"_sampledPageTopColor"];
    if (!_underPageBackgroundColorOverride)
        [self willChangeValueForKey:@"underPageBackgroundColor"];
    [_sampledPageTopColor release];
    _sampledPageTopColor = [color retain];
    if (!_underPageBackgroundColorOverride)
        [self didChangeValueForKey:@"underPageBackgroundColor"];
    [self didChangeValueForKey:@"_sampledPageTopColor"];
}

- (void)_setContinuousSpellCheckingEnabledForTesting:(BOOL)enabled
{
    if (_engine)
        WebKitGTKSetSpellCheckingEnabled(_engine, enabled);
}

- (_WKRemoteObjectRegistry *)_remoteObjectRegistry
{
    if (!_remoteObjectRegistry)
        _remoteObjectRegistry = [[_WKRemoteObjectRegistry alloc] init];
    return _remoteObjectRegistry;
}

- (void)_setAddsVisitedLinks:(BOOL)enabled
{
    _addsVisitedLinks = enabled;
}

- (BOOL)_addsVisitedLinks
{
    return _addsVisitedLinks;
}

- (void)_updateWebContent
{
    [self _pollPageIncludingFrame:self.window != nil];
    if (!_engine)
        return;
    unsigned long revision = WebKitGTKPaintRevision(_engine);
    if (!self.window || (_webImage && revision == _paintedRevision))
        return;

    size_t length;
    unsigned char *png = WebKitGTKCopyPNG(_engine, &length);
    if (!png)
        return;

    NSData *data = [NSData dataWithBytes:png length:length];
    WebKitGTKFree(png);
    NSImage *image = [[NSImage alloc] initWithData:data];
    if (image) {
        [_webImage release];
        _webImage = image;
        _paintedRevision = revision;
        if (!_loading)
            [self _updateSampledPageTopColor:data];
        [self setNeedsDisplay:YES];
        if (_awaitingFirstPagePaint) {
            _awaitingFirstPagePaint = NO;
            // GTK supplies snapshots rather than WebCore's meaningful-paint milestone.
            const NSUInteger firstMeaningfulPaint = 1 << 8;
            SEL selector = @selector(_webView:renderingProgressDidChange:);
            id delegate = self.navigationDelegate;
            if ((_observedRenderingProgressEvents & firstMeaningfulPaint) &&
                [delegate respondsToSelector:selector]) {
                IMP callback = [delegate methodForSelector:selector];
                ((void (*)(id, SEL, WKWebView *, NSUInteger))callback)(
                    delegate, selector, self, firstMeaningfulPaint);
            }
        }
    }
}

- (void)drawRect:(NSRect)dirtyRect
{
    [super drawRect:dirtyRect];
    NSColor *background = _underPageBackgroundColorOverride ?: _backgroundColor;
    if (background) {
        [background setFill];
        NSRectFill(dirtyRect);
    }
    [_webImage drawInRect:[self _contentViewport] fromRect:NSZeroRect
        operation:NSCompositeSourceOver fraction:1.0];
}

- (void)_queuePageState:(WebKitGTKPageState)state
{
    NSString *uri = state.uri ? [NSString stringWithUTF8String:state.uri] : nil;
    NSString *title = state.title ? [NSString stringWithUTF8String:state.title] : nil;
    NSURL *url = uri ? DarlingWebKitGuestURL([NSURL URLWithString:uri]) : nil;

    /* Observer callbacks can reenter WebKit. Deliver after the protocol parser has returned. */
    dispatch_async(dispatch_get_main_queue(), ^{
        if (_pageURL != url && ![_pageURL isEqual:url]) {
            [self willChangeValueForKey:@"URL"];
            [_pageURL release];
            _pageURL = [url copy];
            [self didChangeValueForKey:@"URL"];
        }
        if (_pageTitle != title && ![_pageTitle isEqualToString:title]) {
            [self willChangeValueForKey:@"title"];
            [_pageTitle release];
            _pageTitle = [title copy];
            [self didChangeValueForKey:@"title"];
        }
        if (_estimatedProgress != state.progress) {
            [self willChangeValueForKey:@"estimatedProgress"];
            _estimatedProgress = state.progress;
            [self didChangeValueForKey:@"estimatedProgress"];
        }
        BOOL loading = state.loading != 0;
        if (_loading != loading) {
            [self willChangeValueForKey:@"loading"];
            _loading = loading;
            [self didChangeValueForKey:@"loading"];
        }
        BOOL canGoBack = state.canGoBack != 0;
        if (_canGoBack != canGoBack) {
            [self willChangeValueForKey:@"canGoBack"];
            _canGoBack = canGoBack;
            [self didChangeValueForKey:@"canGoBack"];
        }
        BOOL canGoForward = state.canGoForward != 0;
        if (_canGoForward != canGoForward) {
            [self willChangeValueForKey:@"canGoForward"];
            _canGoForward = canGoForward;
            [self didChangeValueForKey:@"canGoForward"];
        }
        BOOL playingAudio = state.playingAudio != 0;
        if (_playingAudio != playingAudio) {
            [self willChangeValueForKey:@"_isPlayingAudio"];
            _playingAudio = playingAudio;
            [self didChangeValueForKey:@"_isPlayingAudio"];
        }
        if (_cameraCaptureState != state.cameraCaptureState) {
            [self willChangeValueForKey:@"cameraCaptureState"];
            _cameraCaptureState = state.cameraCaptureState;
            [self didChangeValueForKey:@"cameraCaptureState"];
        }
        if (_microphoneCaptureState != state.microphoneCaptureState) {
            [self willChangeValueForKey:@"microphoneCaptureState"];
            _microphoneCaptureState = state.microphoneCaptureState;
            [self didChangeValueForKey:@"microphoneCaptureState"];
        }
        BOOL secure = state.hasOnlySecureContent != 0;
        if (_hasOnlySecureContent != secure) {
            [self willChangeValueForKey:@"hasOnlySecureContent"];
            _hasOnlySecureContent = secure;
            [self didChangeValueForKey:@"hasOnlySecureContent"];
        }
        BOOL fullscreen = state.inFullscreen != 0;
        if (_inFullscreen != fullscreen) {
            [self willChangeValueForKey:@"_isInFullscreen"];
            _inFullscreen = fullscreen;
            [self didChangeValueForKey:@"_isInFullscreen"];
        }
    });
}

@synthesize URL = _pageURL;
@synthesize title = _pageTitle;
@synthesize loading = _loading;
@synthesize estimatedProgress = _estimatedProgress;
@synthesize canGoBack = _canGoBack;
@synthesize canGoForward = _canGoForward;
@synthesize allowsMagnification = _allowsMagnification;
@synthesize hasOnlySecureContent = _hasOnlySecureContent;
@synthesize cameraCaptureState = _cameraCaptureState;
@synthesize microphoneCaptureState = _microphoneCaptureState;

enum { WKMediaAudioMuted = 1 << 0 };

- (NSUInteger)_mediaMutedState
{
    return _pageAudioMuted ? WKMediaAudioMuted : 0;
}

- (void)_setPageMuted:(NSUInteger)mutedState
{
    BOOL audioMuted = (mutedState & WKMediaAudioMuted) != 0;
    if (_pageAudioMuted == audioMuted)
        return;

    [self willChangeValueForKey:@"_mediaMutedState"];
    _pageAudioMuted = audioMuted;
    if (_engine)
        WebKitGTKSetAudioMuted(_engine, audioMuted);
    [self didChangeValueForKey:@"_mediaMutedState"];
}

- (void)_stopMediaCapture
{
    if (_engine)
        WebKitGTKStopMediaCapture(_engine);
}

- (SecTrustRef)serverTrust
{
    // The GTK backend does not transfer its peer certificate chain to AppKit.
    return NULL;
}

- (BOOL)_negotiatedLegacyTLS
{
    // WebKitGTK exposes certificate information, but no negotiated TLS version.
    return NO;
}

- (BOOL)_useSystemAppearance
{
    return _useSystemAppearance;
}

- (void)_setUseSystemAppearance:(BOOL)enabled
{
    _useSystemAppearance = enabled;
    if (_engine)
        WebKitGTKSetPlatformFeature(_engine, "UseSystemAppearance", enabled);
}

- (BOOL)_isPlayingAudio
{
    return _playingAudio;
}

- (BOOL)_isPlayingVideo
{
    NSTimeInterval now = [NSDate timeIntervalSinceReferenceDate];
    if (_engine && _pageURL && now - _lastVideoStateQuery >= 1.0) {
        _lastVideoStateQuery = now;
        NSUInteger generation = _themeColorGeneration;
        [self evaluateJavaScript:@"Array.from(document.querySelectorAll('video')).some("
            "video => !video.paused && !video.ended && video.readyState >= 2)"
            inFrame:nil inContentWorld:[WKContentWorld worldWithName:@"DarlingMediaState"]
            completionHandler:^(id result, NSError *error) {
            if (error || generation != _themeColorGeneration ||
                ![result isKindOfClass:[NSNumber class]])
                return;
            BOOL playing = [result boolValue];
            if (_playingVideo != playing) {
                [self willChangeValueForKey:@"_isPlayingVideo"];
                _playingVideo = playing;
                [self didChangeValueForKey:@"_isPlayingVideo"];
            }
        }];
    }
    return _playingVideo;
}

- (BOOL)_isInFullscreen
{
    return _inFullscreen;
}

- (BOOL)_isPictureInPictureActive
{
    // The offscreen GTK backend does not create picture-in-picture windows.
    return NO;
}

- (pid_t)_webProcessIdentifier
{
    // WebKitGTK does not expose a content process PID through its public API.
    return 0;
}

- (id <WKNavigationDelegate>)navigationDelegate
{
    return [_navigationDelegates anyObject];
}

- (void)setNavigationDelegate:(id <WKNavigationDelegate>)delegate
{
    if (!_navigationDelegates)
        _navigationDelegates = [[NSHashTable weakObjectsHashTable] retain];
    [_navigationDelegates removeAllObjects];
    if (delegate)
        [_navigationDelegates addObject:delegate];
}

static NSMutableDictionary *DarlingWebKitHTTPHeaders(const char *bytes, size_t length)
{
    NSMutableDictionary *fields = [NSMutableDictionary dictionary];
    NSMutableDictionary *names = [NSMutableDictionary dictionary];
    const char *end = bytes + length;
    while (bytes < end) {
        const char *nameEnd = memchr(bytes, 0, end - bytes);
        if (!nameEnd || nameEnd == bytes || nameEnd + 1 == end)
            return nil;
        const char *valueStart = nameEnd + 1;
        const char *valueEnd = memchr(valueStart, 0, end - valueStart);
        if (!valueEnd)
            return nil;

        NSString *name = [[[NSString alloc] initWithBytes:bytes length:nameEnd - bytes
            encoding:NSASCIIStringEncoding] autorelease];
        NSString *value = [[[NSString alloc] initWithBytes:valueStart length:valueEnd - valueStart
            encoding:NSISOLatin1StringEncoding] autorelease];
        if (!name || !value)
            return nil;
        NSString *normalizedName = [name lowercaseString];
        NSString *original = [names objectForKey:normalizedName];
        if (original) {
            value = [NSString stringWithFormat:@"%@, %@", [fields objectForKey:original], value];
            name = original;
        } else {
            [names setObject:name forKey:normalizedName];
        }
        [fields setObject:value forKey:name];
        bytes = valueEnd + 1;
    }
    return fields;
}

- (id<WKResourceInterceptorDelegate>)resourceInterceptorDelegate
{
    return [_resourceInterceptorDelegates anyObject];
}

- (void)setResourceInterceptorDelegate:(id<WKResourceInterceptorDelegate>)delegate
{
    if (!_resourceInterceptorDelegates)
        _resourceInterceptorDelegates = [[NSHashTable weakObjectsHashTable] retain];
    [_resourceInterceptorDelegates removeAllObjects];
    if (delegate)
        [_resourceInterceptorDelegates addObject:delegate];
}

- (void)_deliverResourcePolicy:(WKSubResourceRequest *)resource
    navigation:(id)navigation selector:(SEL)selector tag:(uint32_t)tag
{
    dispatch_async(dispatch_get_main_queue(), ^{
        id<WKResourceInterceptorDelegate> delegate = self.resourceInterceptorDelegate;
        BOOL response = [resource isKindOfClass:[WKSubResourceResponse class]];
        SEL resourceSelector = response ? @selector(webView:decidePolicyForResourceResponse:decisionHandler:)
            : @selector(webView:decidePolicyForResourceRequest:decisionHandler:);
        if (![delegate respondsToSelector:resourceSelector]) {
            [self _deliverPolicy:navigation selector:selector tag:tag];
            return;
        }

        __block BOOL decided = NO;
        void (^reply)(NSInteger, WKResourceConfiguration *) = ^(NSInteger policy, WKResourceConfiguration *configuration) {
            dispatch_async(dispatch_get_main_queue(), ^{
                if (decided)
                    return;
                decided = YES;
                if (policy == 1)
                    [self _deliverPolicy:navigation selector:selector tag:tag];
                else if (_engine)
                    WebKitGTKReplyPolicy(_engine, tag, 0);
            });
        };
        if (response)
            [delegate webView:self decidePolicyForResourceResponse:(WKSubResourceResponse *)resource decisionHandler:reply];
        else
            [delegate webView:self decidePolicyForResourceRequest:resource decisionHandler:reply];
    });
}

- (BOOL)_requestPolicy:(WebKitGTKPolicyInfo)action tag:(uint32_t)tag URI:(const char *)uri
    detail:(const char *)detail headers:(const char *)bytes length:(size_t)headersLength
{
    id <WKNavigationDelegate> delegate = self.navigationDelegate;
    BOOL isResponse = action.kind == WebKitGTKResponsePolicy;
    SEL selector = isResponse ? @selector(webView:decidePolicyForNavigationResponse:decisionHandler:)
        : @selector(webView:decidePolicyForNavigationAction:decisionHandler:);
    SEL resourceSelector = isResponse ? @selector(webView:decidePolicyForResourceResponse:decisionHandler:)
        : @selector(webView:decidePolicyForResourceRequest:decisionHandler:);
    BOOL intercept = [self.resourceInterceptorDelegate respondsToSelector:resourceSelector];
    if (!intercept && ![delegate respondsToSelector:selector])
        return NO;

    NSString *string = [NSString stringWithUTF8String:uri];
    NSURL *url = string ? DarlingWebKitGuestURL([NSURL URLWithString:string]) : nil;
    if (!url)
        return NO;

    NSMutableDictionary *headers = DarlingWebKitHTTPHeaders(bytes, headersLength);
    if (!headers)
        return NO;

    if (isResponse) {
        NSString *mime = *detail ? [NSString stringWithUTF8String:detail] : nil;
        NSInteger length = action.contentLength && action.contentLength <= NSIntegerMax
            ? (NSInteger)action.contentLength : -1;
        NSURLResponse *response;
        if (action.statusCode) {
            response = [[[NSHTTPURLResponse alloc] initWithURL:url statusCode:action.statusCode
                HTTPVersion:@"HTTP/1.1" headerFields:headers] autorelease];
        } else {
            response = [[[NSURLResponse alloc] initWithURL:url MIMEType:mime
                expectedContentLength:length textEncodingName:nil] autorelease];
        }
        WKNavigationResponse *navigation = [[WKNavigationResponse alloc]
            _initWithResponse:response mainFrame:action.isMainFrame canShowMIMEType:action.canShowMIMEType];
        if (intercept) {
            WKSubResourceResponse *resource = [[WKSubResourceResponse alloc] init];
            resource.response = response;
            resource.request = [NSURLRequest requestWithURL:url];
            [self _deliverResourcePolicy:resource navigation:navigation selector:selector tag:tag];
            [resource release];
        } else {
            [self _deliverPolicy:navigation selector:selector tag:tag];
        }
        [navigation release];
        return YES;
    }

    WKNavigationType type = action.navigationType >= 0 && action.navigationType <= WKNavigationTypeFormResubmitted
        ? (WKNavigationType)action.navigationType : WKNavigationTypeOther;
    NSEventModifierFlags modifiers = 0;
    if (action.modifiers & WebKitGTKShift)
        modifiers |= NSShiftKeyMask;
    if (action.modifiers & WebKitGTKControl)
        modifiers |= NSControlKeyMask;
    if (action.modifiers & WebKitGTKAlt)
        modifiers |= NSAlternateKeyMask;
    if (action.modifiers & WebKitGTKMeta)
        modifiers |= NSCommandKeyMask;

    NSInteger button = -1;
    switch (action.button) {
    case 1: button = 0; break;
    case 2: button = 2; break;
    case 3: button = 1; break;
    }
    NSMutableURLRequest *request = [NSMutableURLRequest requestWithURL:url];
    NSString *method = *detail ? [NSString stringWithUTF8String:detail] : nil;
    if (method)
        request.HTTPMethod = method;
    request.allHTTPHeaderFields = headers;
    WKNavigationAction *navigation = [[WKNavigationAction alloc]
        _initWithRequest:request type:type modifiers:modifiers buttonNumber:button];
    if (intercept) {
        WKSubResourceRequest *resource = [[WKSubResourceRequest alloc] init];
        resource.request = request;
        [self _deliverResourcePolicy:resource navigation:navigation selector:selector tag:tag];
        [resource release];
    } else {
        [self _deliverPolicy:navigation selector:selector tag:tag];
    }
    [navigation release];
    return YES;
}

- (void)_deliverPolicy:(id)navigation selector:(SEL)selector tag:(uint32_t)tag
{
    dispatch_async(dispatch_get_main_queue(), ^{
        id <WKNavigationDelegate> currentDelegate = self.navigationDelegate;
        if (![currentDelegate respondsToSelector:selector]) {
            WebKitGTKReplyPolicy(_engine, tag, 1);
            return;
        }

        __block BOOL decided = NO;
        void (^reply)(BOOL) = ^(BOOL allow) {
            dispatch_async(dispatch_get_main_queue(), ^{
                if (decided)
                    return;
                decided = YES;
                WebKitGTKReplyPolicy(_engine, tag, allow);
            });
        };
        if (selector == @selector(webView:decidePolicyForNavigationResponse:decisionHandler:)) {
            [currentDelegate webView:self decidePolicyForNavigationResponse:navigation
                decisionHandler:^(WKNavigationResponsePolicy policy) {
                    reply(policy == WKNavigationResponsePolicyAllow);
                }];
        } else {
            [currentDelegate webView:self decidePolicyForNavigationAction:navigation
                decisionHandler:^(WKNavigationActionPolicy policy) {
                    reply(policy == WKNavigationActionPolicyAllow);
                }];
        }
    });
}

- (WKNavigation *)_navigate:(uint32_t)command text:(const char *)text baseURI:(const char *)baseURI
{
    if (!_engine)
        return nil;

    const char *base = baseURI ? baseURI : "";
    size_t length = command == WebKitGTKLoadMarkup ? strlen(base) + 1 : 0;
    return [self _registerNavigation:WebKitGTKStartNavigation(_engine, command, text,
        text ? strlen(text) + 1 : 0, base, length)];
}

- (WKNavigation *)_registerNavigation:(uint32_t)tag
{
    if (!tag)
        return nil;

    WKNavigation *navigation = [[[WKNavigation alloc] init] autorelease];
    if (!_navigations)
        _navigations = [[NSMutableDictionary alloc] init];
    [_navigations setObject:navigation forKey:@(tag)];
    return navigation;
}

- (void)_loadEvent:(WebKitGTKLoadEvent)event tag:(uint32_t)tag error:(const WebKitGTKLoadError *)error
{
    if (event == WebKitGTKLoadProcessTerminated || event == WebKitGTKLoadDisconnected) {
        WebKitGTKLoadError terminated = { WebKitGTKLoadErrorProcessTerminated, NULL, "Web content process terminated" };
        if (event == WebKitGTKLoadProcessTerminated)
            error = &terminated;
        NSArray *tags = [_navigations allKeys];
        for (NSNumber *pending in tags)
            [self _loadEvent:WebKitGTKLoadProvisionalFailure tag:pending.unsignedIntValue error:error];
        [self _loadEvent:WebKitGTKLoadFailure tag:0 error:error];
        if (event == WebKitGTKLoadProcessTerminated) {
            dispatch_async(dispatch_get_main_queue(), ^{
                id<WKNavigationDelegate> delegate = self.navigationDelegate;
                if ([delegate respondsToSelector:@selector(webViewWebContentProcessDidTerminate:)])
                    [delegate webViewWebContentProcessDidTerminate:self];
            });
        }
        return;
    }
    NSNumber *key = @(tag);
    if (event == WebKitGTKLoadStarted) {
        [_textManipulationTargets removeAllObjects];
        ++_textManipulationGeneration;
    }
    if (!tag && event == WebKitGTKLoadStarted) {
        [_pageNavigation release];
        _pageNavigation = [[WKNavigation alloc] init];
    }
    WKNavigation *navigation = tag ? [_navigations objectForKey:key] : _pageNavigation;
    if (!navigation)
        return;

    NSError *navigationError = nil;
    if (error) {
        NSMutableDictionary *info = [NSMutableDictionary dictionary];
        NSString *description = error->message ? [NSString stringWithUTF8String:error->message] : nil;
        if (description.length)
            info[NSLocalizedDescriptionKey] = description;
        NSString *uri = error->uri ? [NSString stringWithUTF8String:error->uri] : nil;
        NSURL *url = uri.length ? DarlingWebKitGuestURL([NSURL URLWithString:uri]) : nil;
        if (url) {
            info[NSURLErrorFailingURLErrorKey] = url;
            info[NSURLErrorFailingURLStringErrorKey] = url.absoluteString;
        }

        NSString *domain = NSURLErrorDomain;
        NSInteger code = NSURLErrorUnknown;
        switch (error->code) {
        case WebKitGTKLoadErrorUnsupportedURL: code = NSURLErrorUnsupportedURL; break;
        case WebKitGTKLoadErrorCancelled: code = NSURLErrorCancelled; break;
        case WebKitGTKLoadErrorFileNotFound: code = NSURLErrorFileDoesNotExist; break;
        case WebKitGTKLoadErrorPolicyInterrupted:
            domain = WebKitErrorDomain;
            code = 102; // WebKitErrorFrameLoadInterruptedByPolicyChange
            break;
        case WebKitGTKLoadErrorProcessTerminated:
            domain = WKErrorDomain;
            code = WKErrorWebContentProcessTerminated;
            break;
        }
        navigationError = [NSError errorWithDomain:domain code:code userInfo:info];
    }
    BOOL navigationFailed = error && error->code != WebKitGTKLoadErrorCancelled &&
        error->code != WebKitGTKLoadErrorPolicyInterrupted;
    dispatch_async(dispatch_get_main_queue(), ^{
        id <WKNavigationDelegate> delegate = self.navigationDelegate;
        switch (event) {
        case WebKitGTKLoadDisconnected:
        case WebKitGTKLoadProcessTerminated:
            break;
        case WebKitGTKLoadStarted:
            _lastNavigationFailed = NO;
            _themeColorGeneration++;
            [self _setThemeColor:nil];
            _awaitingFirstPagePaint = NO;
            if ([delegate respondsToSelector:@selector(webView:didStartProvisionalNavigation:)])
                [delegate webView:self didStartProvisionalNavigation:navigation];
            break;
        case WebKitGTKLoadRedirected:
            if ([delegate respondsToSelector:@selector(webView:didReceiveServerRedirectForProvisionalNavigation:)])
                [delegate webView:self didReceiveServerRedirectForProvisionalNavigation:navigation];
            break;
        case WebKitGTKLoadCommitted:
            _awaitingFirstPagePaint = YES;
            if ([delegate respondsToSelector:@selector(webView:didCommitNavigation:)])
                [delegate webView:self didCommitNavigation:navigation];
            break;
        case WebKitGTKLoadFinished:
            [self _updateThemeColor];
            if (_addsVisitedLinks)
                [_configuration._visitedLinkStore addVisitedLinkWithURL:self.URL];
            if ([delegate respondsToSelector:@selector(webView:didFinishNavigation:)])
                [delegate webView:self didFinishNavigation:navigation];
            break;
        case WebKitGTKLoadProvisionalFailure:
        case WebKitGTKLoadFailure: {
            _lastNavigationFailed = navigationFailed;
            if (event == WebKitGTKLoadProvisionalFailure) {
                if ([delegate respondsToSelector:@selector(webView:didFailProvisionalNavigation:withError:)])
                    [delegate webView:self didFailProvisionalNavigation:navigation withError:navigationError];
            } else if ([delegate respondsToSelector:@selector(webView:didFailNavigation:withError:)]) {
                [delegate webView:self didFailNavigation:navigation withError:navigationError];
            }
            break;
        }
        }
    });

    if (event >= WebKitGTKLoadFinished) {
        if (tag) {
            [_navigations removeObjectForKey:key];
        } else {
            [_pageNavigation release];
            _pageNavigation = nil;
        }
    }
}

- (void)startDownloadUsingRequest:(NSURLRequest *)request completionHandler:(void (^)(WKDownload *))completionHandler
{
    WKDownload *download = [[[WKDownload alloc] _initWithWebView:self request:request] autorelease];
    dispatch_async(dispatch_get_main_queue(), ^{
        if (completionHandler)
            completionHandler(download);
        [download _startWithResumeData:nil];
    });
}

- (void)resumeDownloadFromResumeData:(NSData *)resumeData completionHandler:(void (^)(WKDownload *))completionHandler
{
    WKDownload *download = [[[WKDownload alloc] _initWithWebView:self request:nil] autorelease];
    dispatch_async(dispatch_get_main_queue(), ^{
        if (completionHandler)
            completionHandler(download);
        [download _startWithResumeData:resumeData];
    });
}

- (WKNavigation *)loadRequest:(NSURLRequest *)request
{
    const char *uri = DarlingWebKitHostURL(request.URL).absoluteString.UTF8String;
    if (!_engine || !uri || ![request.HTTPMethod isEqualToString:@"GET"]
        || request.HTTPBody || request.HTTPBodyStream)
        return nil;

    NSDictionary *fields = request.allHTTPHeaderFields;
    if (!fields.count) {
        WKNavigation *navigation = [self _navigate:WebKitGTKLoadURL text:uri baseURI:NULL];
        [navigation _setRequest:request];
        return navigation;
    }

    NSString *scheme = [request.URL.scheme lowercaseString];
    if (![scheme isEqualToString:@"http"] && ![scheme isEqualToString:@"https"])
        return nil;

    NSMutableData *headers = [NSMutableData data];
    const char terminator = 0;
    for (NSString *name in fields) {
        NSString *value = [fields objectForKey:name];
        NSData *nameBytes = [name dataUsingEncoding:NSASCIIStringEncoding];
        NSData *valueBytes = [value dataUsingEncoding:NSISOLatin1StringEncoding];
        if (!nameBytes.length || !valueBytes || memchr(nameBytes.bytes, 0, nameBytes.length)
            || (valueBytes.length && memchr(valueBytes.bytes, 0, valueBytes.length)))
            return nil;
        [headers appendData:nameBytes];
        [headers appendBytes:&terminator length:1];
        [headers appendData:valueBytes];
        [headers appendBytes:&terminator length:1];
    }
    WKNavigation *navigation = [self _registerNavigation:WebKitGTKStartNavigation(_engine, WebKitGTKLoadURL, uri, strlen(uri) + 1,
        headers.bytes, headers.length)];
    [navigation _setRequest:request];
    return navigation;
}

- (WKNavigation *)loadData:(NSData *)data MIMEType:(NSString *)MIMEType
    characterEncodingName:(NSString *)encoding baseURL:(NSURL *)baseURL
{
    if (!_engine || !data)
        return nil;

    NSURL *hostBase = DarlingWebKitHostURL(baseURL);
    if (baseURL && !hostBase)
        return nil;
    NSMutableData *metadata = [NSMutableData data];
    const char terminator = 0;
    for (NSString *value in @[MIMEType ?: @"", encoding ?: @"", hostBase.absoluteString ?: @""]) {
        NSData *bytes = [value dataUsingEncoding:NSUTF8StringEncoding];
        if (!bytes || (bytes.length && memchr(bytes.bytes, 0, bytes.length)))
            return nil;
        [metadata appendData:bytes];
        [metadata appendBytes:&terminator length:1];
    }
    return [self _registerNavigation:WebKitGTKStartNavigation(_engine, WebKitGTKLoadData,
        metadata.bytes, metadata.length, data.bytes, data.length)];
}

- (void)_loadAlternateHTMLString:(NSString *)string baseURL:(NSURL *)baseURL
    forUnreachableURL:(NSURL *)unreachableURL
{
    const char *html = string.UTF8String;
    const char *failedURI = DarlingWebKitHostURL(unreachableURL).absoluteString.UTF8String;
    NSURL *hostBase = DarlingWebKitHostURL(baseURL);
    const char *base = hostBase.absoluteString.UTF8String ?: "";
    if (!_engine || !html || !failedURI || !*failedURI || (baseURL && !hostBase))
        return;

    NSMutableData *locations = [NSMutableData dataWithBytes:failedURI length:strlen(failedURI) + 1];
    [locations appendBytes:base length:strlen(base) + 1];
    [self _registerNavigation:WebKitGTKStartNavigation(_engine, WebKitGTKLoadAlternateMarkup,
        html, strlen(html) + 1, locations.bytes, locations.length)];
}

- (WKNavigation *)loadHTMLString:(NSString *)string baseURL:(NSURL *)baseURL
{
    const char *html = string.UTF8String;
    NSURL *hostBase = DarlingWebKitHostURL(baseURL);
    if (!html || (baseURL && !hostBase))
        return nil;
    return [self _navigate:WebKitGTKLoadMarkup text:html baseURI:hostBase.absoluteString.UTF8String];
}

- (WKNavigation *)loadSimulatedRequest:(NSURLRequest *)request responseHTMLString:(NSString *)string
{
    if (!request.URL)
        return nil;
    WKNavigation *navigation = [self loadHTMLString:string baseURL:request.URL];
    [navigation _setRequest:request];
    return navigation;
}

- (WKNavigation *)reload
{
    return self.URL ? [self _navigate:WebKitGTKReloadPage text:NULL baseURI:NULL] : nil;
}

- (WKNavigation *)reloadFromOrigin
{
    return self.URL ? [self _navigate:WebKitGTKReloadFromOrigin text:NULL baseURI:NULL] : nil;
}

- (WKBackForwardList *)backForwardList
{
    if (!_backForwardList)
        _backForwardList = [[WKBackForwardList alloc] init];
    return _backForwardList;
}

- (WKNavigation *)goToBackForwardListItem:(WKBackForwardListItem *)item
{
    uint32_t identifier = [_backForwardList _identifierForItem:item];
    if (!_engine || !identifier)
        return nil;
    return [self _registerNavigation:WebKitGTKStartNavigation(_engine, WebKitGTKGoToHistoryItem,
        &identifier, sizeof(identifier), NULL, 0)];
}

- (WKNavigation *)goBack
{
    return self.canGoBack ? [self _navigate:WebKitGTKBack text:NULL baseURI:NULL] : nil;
}

- (WKNavigation *)goForward
{
    return self.canGoForward ? [self _navigate:WebKitGTKForward text:NULL baseURI:NULL] : nil;
}

- (BOOL)_submitJavaScript:(NSString *)script world:(WKContentWorld *)world mode:(WebKitGTKScriptMode)mode
    completionHandler:(void (^)(id, NSError *))completionHandler
{
    NSData *source = [script dataUsingEncoding:NSUTF8StringEncoding];
    if (_engine && source && [NSThread isMainThread]) {
        struct DarlingWebKitScriptRequest *request = malloc(sizeof(*request));
        if (request) {
            request->completion = [completionHandler copy];
            request->legacyString = mode == WebKitGTKScriptLegacyString;
            const char *bytes = source.length ? source.bytes : "";
            WebKitGTKEvaluate(_engine, bytes, source.length, [world _engineName].UTF8String, mode, DarlingWebKitScriptFinished, request);
            return YES;
        }
    }
    return NO;
}

- (void)_waitForEngineReply:(const BOOL *)finished
{
    /* Pump only this connection. The caller may already be on the main dispatch queue. */
    uint64_t deadline = clock_gettime_nsec_np(CLOCK_MONOTONIC) + 5 * NSEC_PER_SEC;
    while (_engine && !*finished && clock_gettime_nsec_np(CLOCK_MONOTONIC) < deadline) {
        [self _pollPageIncludingFrame:NO];
        if (!*finished)
            usleep(1000);
    }
}

- (NSString *)_evaluateLegacyJavaScript:(NSString *)script
{
    __block BOOL finished = NO;
    __block NSString *result = nil;
    if (![self _submitJavaScript:script world:nil mode:WebKitGTKScriptLegacyString completionHandler:^(id value, NSError *error) {
        if (!finished && !error)
            result = [value retain];
        finished = YES;
    }])
        return @"";

    [self _waitForEngineReply:&finished];
    finished = YES;
    return [result autorelease] ?: @"";
}

- (void)evaluateJavaScript:(NSString *)script completionHandler:(void (^)(id, NSError *))completionHandler
{
    [self evaluateJavaScript:script inFrame:nil inContentWorld:[WKContentWorld pageWorld]
        completionHandler:completionHandler];
}

- (void)evaluateJavaScript:(NSString *)script inFrame:(WKFrameInfo *)frame
    inContentWorld:(WKContentWorld *)world completionHandler:(void (^)(id, NSError *))completionHandler
{
    if ((!frame && [self _submitJavaScript:script world:world mode:WebKitGTKScriptEvaluate completionHandler:completionHandler])
        || !completionHandler)
        return;

    dispatch_async(dispatch_get_main_queue(), ^{
        WKErrorCode code = frame ? WKErrorJavaScriptInvalidFrameTarget : WKErrorUnknown;
        NSString *description = frame ? @"Invalid JavaScript frame target" : @"JavaScript evaluation is unavailable";
        NSError *error = [NSError errorWithDomain:WKErrorDomain code:code
            userInfo:@{NSLocalizedDescriptionKey: description}];
        completionHandler(nil, error);
    });
}

static BOOL AppendJavaScriptArgument(NSMutableString *source, id value, unsigned depth)
{
    if (depth > 64 || source.length >= WebKitGTKMaxMessageSize)
        return NO;

    if ([value isKindOfClass:[NSDate class]]) {
        double milliseconds = [value timeIntervalSince1970] * 1000;
        if (!isfinite(milliseconds))
            return NO;
        [source appendFormat:@"new Date(%.17g)", milliseconds];
    } else if ([value isKindOfClass:[NSArray class]]) {
        [source appendString:@"["];
        BOOL needsComma = NO;
        for (id element in value) {
            if (needsComma)
                [source appendString:@","];
            if (!AppendJavaScriptArgument(source, element, depth + 1))
                return NO;
            needsComma = YES;
        }
        [source appendString:@"]"];
    } else if ([value isKindOfClass:[NSDictionary class]]) {
        [source appendString:@"{"];
        BOOL needsComma = NO;
        for (id key in value) {
            if (![key isKindOfClass:[NSString class]])
                return NO;
            if (needsComma)
                [source appendString:@","];
            // Computed keys keep "__proto__" an ordinary property.
            [source appendString:@"["];
            if (!AppendJavaScriptArgument(source, key, depth + 1))
                return NO;
            [source appendString:@"]:"];
            if (!AppendJavaScriptArgument(source, [value objectForKey:key], depth + 1))
                return NO;
            needsComma = YES;
        }
        [source appendString:@"}"];
    } else {
        if (![value isKindOfClass:[NSString class]] && ![value isKindOfClass:[NSNumber class]]
            && value != [NSNull null])
            return NO;
        NSData *json = [NSJSONSerialization dataWithJSONObject:@[value] options:0 error:NULL];
        if (json.length < 2 || json.length > WebKitGTKMaxMessageSize)
            return NO;
        NSString *literal = [[[NSString alloc] initWithBytes:(const char *)json.bytes + 1
            length:json.length - 2 encoding:NSUTF8StringEncoding] autorelease];
        if (!literal)
            return NO;
        [source appendString:literal];
    }
    return source.length < WebKitGTKMaxMessageSize;
}

- (void)callAsyncJavaScript:(NSString *)functionBody arguments:(NSDictionary<NSString *, id> *)arguments
    inFrame:(WKFrameInfo *)frame inContentWorld:(WKContentWorld *)world
    completionHandler:(void (^)(id, NSError *))completionHandler
{
    NSString *failure = frame ? @"Invalid JavaScript frame target" : @"JavaScript evaluation is unavailable";
    WKErrorCode code = frame ? WKErrorJavaScriptInvalidFrameTarget : WKErrorUnknown;
    if (!frame && functionBody) {
        NSMutableString *parameters = [NSMutableString string];
        NSMutableString *values = [NSMutableString string];
        BOOL valid = !arguments || [arguments isKindOfClass:[NSDictionary class]];
        if (valid) {
            for (id key in arguments) {
                NSData *scalars = [key isKindOfClass:[NSString class]]
                    ? [key dataUsingEncoding:NSUTF32LittleEndianStringEncoding] : nil;
                if (!scalars.length || scalars.length > WebKitGTKMaxMessageSize / 4
                    || parameters.length + scalars.length * 3 > WebKitGTKMaxMessageSize
                    || !AppendJavaScriptArgument(values, [arguments objectForKey:key], 0)) {
                    valid = NO;
                    break;
                }
                // Escaping every scalar lets JavaScript validate the identifier
                // while keeping punctuation in the name out of the function syntax.
                const uint32_t *characters = scalars.bytes;
                for (NSUInteger i = 0; i < scalars.length / sizeof(*characters); ++i)
                    [parameters appendFormat:@"\\u{%x}", characters[i]];
                [parameters appendString:@","];
                [values appendString:@","];
            }
        }
        if (valid) {
            NSString *body = arguments.count
                ? [NSString stringWithFormat:@"return await (async (%@) => {\n%@\n})(%@);",
                    parameters, functionBody, values]
                : functionBody;
            if ([self _submitJavaScript:body world:world mode:WebKitGTKScriptCallAsync
                completionHandler:completionHandler])
                return;
        } else {
            failure = @"Invalid JavaScript arguments";
            code = WKErrorJavaScriptExceptionOccurred;
        }
    }
    if (completionHandler) {
        dispatch_async(dispatch_get_main_queue(), ^{
            NSError *error = [NSError errorWithDomain:WKErrorDomain code:code
                userInfo:@{NSLocalizedDescriptionKey: failure}];
            completionHandler(nil, error);
        });
    }
}

- (BOOL)_submitFindString:(NSString *)string configuration:(WKFindConfiguration *)configuration
    reply:(WebKitGTKBinaryReply)reply context:(void *)context
{
    NSData *bytes = [string dataUsingEncoding:NSUTF8StringEncoding];
    const char *query = string.UTF8String;
    if (![NSThread isMainThread] || !_engine || !query || !bytes
        || (bytes.length && memchr(bytes.bytes, 0, bytes.length)))
        return NO;

    uint32_t flags = 0;
    if (!configuration.caseSensitive)
        flags |= WebKitGTKFindCaseInsensitive;
    if (configuration.backwards)
        flags |= WebKitGTKFindBackwards;
    if (!configuration || configuration.wraps)
        flags |= WebKitGTKFindWrap;
    WebKitGTKFind(_engine, query, flags, reply, context);
    return YES;
}

- (void)findString:(NSString *)string withConfiguration:(WKFindConfiguration *)configuration
    completionHandler:(void (^)(WKFindResult *))completionHandler
{
    void (^completion)(WKFindResult *) = [completionHandler copy];
    if (![self _submitFindString:string configuration:configuration reply:DarlingWebKitFindFinished context:completion])
        DarlingWebKitFindFinished(NULL, 0, completion);
}

- (BOOL)_findLegacyString:(NSString *)string configuration:(WKFindConfiguration *)configuration
{
    __block BOOL finished = NO;
    __block BOOL found = NO;
    void (^completion)(BOOL) = [^(BOOL matched) {
        found = matched;
        finished = YES;
    } copy];
    if (![self _submitFindString:string configuration:configuration reply:DarlingWebKitLegacyFindFinished context:completion]) {
        [completion release];
        return NO;
    }
    [self _waitForEngineReply:&finished];
    return finished && found;
}

- (void)_takeSnapshotWithConfiguration:(WKSnapshotConfiguration *)configuration
    transparentBackground:(BOOL)transparent
    completionHandler:(void (^)(NSImage *, NSError *))completionHandler
{
    if (!completionHandler)
        return;

    if (![NSThread isMainThread] || !_engine) {
        DarlingWebKitSnapshotFinished(NULL, 0, [completionHandler copy]);
        return;
    }

    NSRect bounds = self.bounds;
    NSRect rect = configuration ? NSRectFromCGRect(configuration.rect) : bounds;
    if (rect.origin.x == INFINITY && rect.origin.y == INFINITY
        && rect.size.width == 0 && rect.size.height == 0)
        rect = bounds;

    double width = configuration.snapshotWidth ? configuration.snapshotWidth.doubleValue : rect.size.width;
    double height = width * rect.size.height / rect.size.width;
    if (!isfinite(width) || !isfinite(height)
        || width <= 0 || height <= 0 || width > INT32_MAX || height > INT32_MAX
        || rect.size.width <= 0 || rect.size.height <= 0
        || (double)bounds.size.width > INT32_MAX || (double)bounds.size.height > INT32_MAX
        || !NSContainsRect(bounds, rect)) {
        DarlingWebKitSnapshotFinished(NULL, 0, [completionHandler copy]);
        return;
    }

    double x = NSMinX(rect) - NSMinX(bounds);
    double y = self.isFlipped ? NSMinY(rect) - NSMinY(bounds) : NSMaxY(bounds) - NSMaxY(rect);
    WebKitGTKSnapshotOptions options = {
        .x = floor(x),
        .y = floor(y),
        .width = ceil(x + rect.size.width) - floor(x),
        .height = ceil(y + rect.size.height) - floor(y),
        .outputWidth = ceil(width),
        .outputHeight = ceil(height),
        .afterUpdates = !configuration || configuration.afterScreenUpdates,
        .transparentBackground = transparent,
    };
    WebKitGTKTakeSnapshot(_engine, options, DarlingWebKitSnapshotFinished, [completionHandler copy]);
}

- (void)takeSnapshotWithConfiguration:(WKSnapshotConfiguration *)configuration
    completionHandler:(void (^)(NSImage *, NSError *))completionHandler
{
    [self _takeSnapshotWithConfiguration:configuration transparentBackground:NO completionHandler:completionHandler];
}

- (void)createPDFWithConfiguration:(WKPDFConfiguration *)configuration
    completionHandler:(void (^)(NSData *, NSError *))completionHandler
{
    if (!completionHandler)
        return;
    WKSnapshotConfiguration *snapshot = [[[WKSnapshotConfiguration alloc] init] autorelease];
    if (configuration)
        snapshot.rect = configuration.rect;
    BOOL transparent = configuration.allowTransparentBackground;
    CGSize size = CGRectIsNull(snapshot.rect) ? NSRectToCGRect(self.bounds).size : snapshot.rect.size;
    [self _takeSnapshotWithConfiguration:snapshot transparentBackground:transparent
        completionHandler:^(NSImage *image, NSError *error) {
            if (error) {
                completionHandler(nil, error);
                return;
            }
            NSBitmapImageRep *bitmap = [[image representations] firstObject];
            CGImageRef pixels = [bitmap isKindOfClass:[NSBitmapImageRep class]] ? [bitmap CGImage] : NULL;
            NSMutableData *data = [NSMutableData data];
            CGRect page = CGRectMake(0, 0, size.width, size.height);
            CGDataConsumerRef consumer = CGDataConsumerCreateWithCFData((CFMutableDataRef)data);
            CGContextRef context = pixels && consumer ? CGPDFContextCreate(consumer, &page, NULL) : NULL;
            if (consumer)
                CGDataConsumerRelease(consumer);
            if (context) {
                CGContextBeginPage(context, &page);
                if (!transparent) {
                    CGContextSetRGBFillColor(context, 1, 1, 1, 1);
                    CGContextFillRect(context, page);
                }
                CGContextDrawImage(context, page, pixels);
                CGContextEndPage(context);
                CGPDFContextClose(context);
                CGContextRelease(context);
            }
            if ([data length] > 0)
                completionHandler(data, nil);
            else
                completionHandler(nil, [NSError errorWithDomain:WKErrorDomain code:WKErrorUnknown
                    userInfo:@{NSLocalizedDescriptionKey: @"Could not generate the web view PDF"}]);
        }];
}

- (void)_getApplicationManifestWithCompletionHandler:(void (^)(_WKApplicationManifest *))completionHandler
{
    if (!completionHandler)
        return;
    NSString *script =
        @"const link = document.querySelector('link[rel~=manifest]');"
         "if (!link || !link.href) return null;"
         "const documentURL = document.URL;"
         "const response = await fetch(link.href, {credentials: link.crossOrigin === 'use-credentials' ? 'include' : 'omit'});"
         "if (!response.ok) return null;"
         "return JSON.stringify({manifestURL: response.url || link.href, documentURL, json: await response.text()});";
    [self callAsyncJavaScript:script arguments:nil inFrame:nil
                 inContentWorld:[WKContentWorld worldWithName:@"DarlingApplicationManifest"]
             completionHandler:^(id result, NSError *error) {
        _WKApplicationManifest *manifest = nil;
        if (!error && [result isKindOfClass:[NSString class]]) {
            NSData *data = [result dataUsingEncoding:NSUTF8StringEncoding];
            NSDictionary *payload = [NSJSONSerialization JSONObjectWithData:data options:0 error:NULL];
            if ([payload isKindOfClass:[NSDictionary class]]) {
                manifest = [[[_WKApplicationManifest alloc]
                    initWithJSONData:[payload[@"json"] dataUsingEncoding:NSUTF8StringEncoding]
                    manifestURL:[NSURL URLWithString:payload[@"manifestURL"]]
                    documentURL:[NSURL URLWithString:payload[@"documentURL"]]] autorelease];
            }
        }
        completionHandler(manifest);
    }];
}

- (void)_frames:(void (^)(_WKFrameTreeNode *))completionHandler
{
    if (!completionHandler)
        return;
    NSString *script =
        @"(() => {"
         "let remaining = 256;"
         "function visit(doc, depth) {"
         "  const node = {url: doc.URL, children: []};"
         "  if (depth >= 32) return node;"
         "  for (const frame of doc.querySelectorAll('iframe, frame')) {"
         "    if (--remaining < 0) break;"
         "    const child = frame.contentDocument;"
         "    node.children.push(child ? visit(child, depth + 1) : {url: frame.src || 'about:blank', children: []});"
         "  }"
         "  return node;"
         "}"
         "return JSON.stringify(visit(document, 0));"
         "})()";
    [self evaluateJavaScript:script inFrame:nil inContentWorld:[WKContentWorld worldWithName:@"DarlingFrameTree"]
           completionHandler:^(id result, NSError *error) {
        NSDictionary *tree = nil;
        if (!error && [result isKindOfClass:[NSString class]])
            tree = [NSJSONSerialization JSONObjectWithData:[result dataUsingEncoding:NSUTF8StringEncoding]
                                                    options:0 error:NULL];
        _WKFrameTreeNode *root = tree ? [[[_WKFrameTreeNode alloc] _initWithTree:tree webView:self mainFrame:YES] autorelease] : nil;
        completionHandler(root);
    }];
}

- (id<_WKTextManipulationDelegate>)_textManipulationDelegate
{
    return [_textManipulationDelegates anyObject];
}

- (void)_setTextManipulationDelegate:(id<_WKTextManipulationDelegate>)delegate
{
    if (!_textManipulationDelegates)
        _textManipulationDelegates = [[NSHashTable weakObjectsHashTable] retain];
    [_textManipulationDelegates removeAllObjects];
    if (delegate)
        [_textManipulationDelegates addObject:delegate];
}

- (void)_startTextManipulationsWithConfiguration:(_WKTextManipulationConfiguration *)configuration
                                      completion:(void (^)(void))completion
{
    if (![self _textManipulationDelegate]) {
        if (completion)
            completion();
        return;
    }
    NSMutableArray *rules = [NSMutableArray array];
    for (_WKTextManipulationExclusionRule *rule in configuration.exclusionRules) {
        [rules addObject:@{@"exclude": @(rule.isExclusion), @"element": rule.elementName ?: @"",
                           @"attribute": rule.attributeName ?: @"", @"value": rule.attributeValue ?: @"",
                           @"className": rule.className ?: @""}];
    }
    NSString *script =
        @"const entries = []; let remaining = 65536;"
         "function visit(doc, framePath) {"
         "  const depth = framePath.length;"
         "  if (!doc.body || depth > 16) return;"
         "  const walker = doc.createTreeWalker(doc.body, NodeFilter.SHOW_TEXT);"
         "  let node;"
         "  while (entries.length < 500 && remaining > 0 && (node = walker.nextNode())) {"
         "    const parent = node.parentElement, text = node.data;"
         "    if (!parent || !text.trim() || text.length > remaining || parent.closest('script,style,textarea,[contenteditable=true]')) continue;"
         "    let excluded = false;"
         "    for (let element = parent; element; element = element.parentElement) {"
         "      const rule = rules.find(r => r.element === element.localName ||"
         "        (r.className && element.classList.contains(r.className)) ||"
         "        (r.attribute && element.getAttribute(r.attribute) === r.value));"
         "      if (rule) { excluded = rule.exclude; break; }"
         "    }"
         "    const id = session + ':' + entries.length;"
         "    const path = [];"
         "    for (let current = node; current !== doc; current = current.parentNode)"
         "      path.unshift(Array.prototype.indexOf.call(current.parentNode.childNodes, current));"
         "    entries.push({id, text, excluded, framePath, path, subframe: depth > 0}); remaining -= text.length;"
         "  }"
         "  if (subframes) for (const [index, frame] of Array.from(doc.querySelectorAll('iframe, frame')).entries()) {"
         "    if (entries.length >= 500 || remaining <= 0) break;"
         "    if (frame.contentDocument) visit(frame.contentDocument, [...framePath, index]);"
         "  }"
         "}"
         "visit(document, []); return JSON.stringify(entries);";
    NSDictionary *arguments = @{@"session": [[NSProcessInfo processInfo] globallyUniqueString],
                                @"rules": rules, @"subframes": @(configuration.includeSubframes)};
    NSUInteger generation = ++_textManipulationGeneration;
    [self callAsyncJavaScript:script arguments:arguments inFrame:nil
                 inContentWorld:[WKContentWorld worldWithName:@"DarlingTextManipulation"]
             completionHandler:^(id result, NSError *error) {
        if (generation != _textManipulationGeneration) {
            if (completion)
                completion();
            return;
        }
        NSMutableArray *items = [NSMutableArray array];
        if (!_textManipulationTargets)
            _textManipulationTargets = [[NSMutableDictionary alloc] init];
        [_textManipulationTargets removeAllObjects];
        if (!error && [result isKindOfClass:[NSString class]]) {
            NSArray *entries = [NSJSONSerialization JSONObjectWithData:[result dataUsingEncoding:NSUTF8StringEncoding]
                                                                options:0 error:NULL];
            for (NSDictionary *entry in entries) {
                _textManipulationTargets[entry[@"id"]] = entry;
                _WKTextManipulationToken *token = [[[_WKTextManipulationToken alloc] init] autorelease];
                token.identifier = entry[@"id"];
                token.content = entry[@"text"];
                token.excluded = [entry[@"excluded"] boolValue];
                [items addObject:[[[_WKTextManipulationItem alloc]
                    initWithIdentifier:token.identifier tokens:@[token] isSubframe:[entry[@"subframe"] boolValue]
                    isCrossSiteSubframe:NO] autorelease]];
            }
        }
        id<_WKTextManipulationDelegate> delegate = [self _textManipulationDelegate];
        if (items.count && [delegate respondsToSelector:@selector(_webView:didFindTextManipulationItems:)])
            [delegate _webView:self didFindTextManipulationItems:items];
        else if ([delegate respondsToSelector:@selector(_webView:didFindTextManipulationItem:)])
            for (_WKTextManipulationItem *item in items)
                [delegate _webView:self didFindTextManipulationItem:item];
        if (completion)
            completion();
    }];
}

- (void)_completeTextManipulationForItems:(NSArray<_WKTextManipulationItem *> *)items
                              completion:(void (^)(NSArray<NSError *> *))completion
{
    NSMutableArray *changes = [NSMutableArray array];
    for (_WKTextManipulationItem *item in items) {
        _WKTextManipulationToken *token = item.tokens.count == 1 ? item.tokens[0] : nil;
        [changes addObject:@{@"id": item.identifier ?: @"", @"token": token.identifier ?: @"",
                             @"text": token.content ?: @"",
                             @"entry": (item.identifier ? _textManipulationTargets[item.identifier] : nil) ?: [NSNull null]}];
    }
    NSString *script =
        @"return JSON.stringify(changes.map(change => {"
         "  const entry = change.entry;"
         "  if (!entry) return 2;"
         "  if (change.id !== change.token) return 3;"
         "  let node = document;"
         "  for (const index of entry.framePath) node = node?.querySelectorAll('iframe, frame')[index]?.contentDocument;"
         "  for (const index of entry.path) node = node?.childNodes[index];"
         "  if (!node || node.nodeType !== 3 || node.data !== entry.text) return 1;"
         "  if (entry.excluded && entry.text !== change.text) return 4;"
         "  node.data = change.text; return -1;"
         "}));";
    NSArray *submittedItems = [[items copy] autorelease];
    [self callAsyncJavaScript:script arguments:@{@"changes": changes} inFrame:nil
                 inContentWorld:[WKContentWorld worldWithName:@"DarlingTextManipulation"]
             completionHandler:^(id result, NSError *error) {
        NSMutableArray *errors = [NSMutableArray array];
        NSArray *results = nil;
        if (!error && [result isKindOfClass:[NSString class]])
            results = [NSJSONSerialization JSONObjectWithData:[result dataUsingEncoding:NSUTF8StringEncoding]
                                                      options:0 error:NULL];
        for (NSUInteger index = 0; index < submittedItems.count; index++) {
            NSInteger code = index < results.count ? [results[index] integerValue] : 0;
            if (code >= 0)
                [errors addObject:[NSError errorWithDomain:_WKTextManipulationItemErrorDomain code:code
                    userInfo:@{_WKTextManipulationItemErrorItemKey: submittedItems[index]}]];
            else if ([submittedItems[index] identifier])
                [_textManipulationTargets removeObjectForKey:[submittedItems[index] identifier]];
        }
        if (completion)
            completion(errors.count ? errors : nil);
    }];
}

- (void)_completeTextManipulation:(_WKTextManipulationItem *)item completion:(void (^)(BOOL))completion
{
    if (!item) {
        if (completion)
            completion(NO);
        return;
    }
    [self _completeTextManipulationForItems:@[item] completion:^(NSArray *errors) {
        if (completion)
            completion(!errors.count);
    }];
}

- (void)stopLoading
{
    [self _cancelSchemeTasks];
    if (_engine)
        WebKitGTKStop(_engine);
}

@end

#else

#import <Foundation/Foundation.h>

@interface WKWebView : NSObject
@end

@implementation WKWebView

- (NSMethodSignature *)methodSignatureForSelector:(SEL)aSelector {
    return [NSMethodSignature signatureWithObjCTypes: "v@:"];
}

- (void)forwardInvocation:(NSInvocation *)anInvocation {
    NSLog(@"Stub called: %@ in %@", NSStringFromSelector([anInvocation selector]), [self class]);
}

@end

#endif
