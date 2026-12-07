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
#import <AppKit/NSEvent.h>
#import <AppKit/NSWindow.h>
#import <dispatch/dispatch.h>
#include <math.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#import <WebKit/WKNavigation.h>
#import <WebKit/WKBackForwardList.h>
#import <WebKit/WKNavigationAction.h>
#import <WebKit/WKNavigationDelegate.h>
#import <WebKit/WKNavigationResponse.h>
#import <WebKit/WKPreferences.h>
#import <WebKit/WKSnapshotConfiguration.h>
#import <WebKit/WKScriptMessage.h>
#import <WebKit/WKUserContentController.h>
#import <WebKit/WKUserScript.h>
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
    if (![NSThread isMainThread])
        return;

    NSSize size = self.bounds.size;
    WKWebpagePreferences *preferences = _configuration.defaultWebpagePreferences;
    _engine = WebKitGTKCreate(size.width, size.height, _configuration.preferences.javaScriptEnabled,
        !preferences || preferences.allowsContentJavaScript);
    if (!_engine)
        return;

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
    [self _updateUserAgent];
    [_configuration.preferences addObserver:self forKeyPath:@"minimumFontSize"
        options:NSKeyValueObservingOptionInitial context:&DarlingWebKitPreferencesContext];
    [_configuration.preferences addObserver:self forKeyPath:@"javaScriptEnabled"
        options:0 context:&DarlingWebKitPreferencesContext];
    WebKitGTKObserveState(_engine, DarlingWebKitPageState, self);
    WebKitGTKObserveHistory(_engine, DarlingWebKitHistoryChanged, self.backForwardList);
    WebKitGTKObserveLoads(_engine, DarlingWebKitLoadEvent, self);
    WebKitGTKObserveMessages(_engine, DarlingWebKitPageMessage, self);
    WebKitGTKObserveDialogs(_engine, DarlingWebKitDialog, self);
    WebKitGTKObservePolicy(_engine, DarlingWebKitRequestPolicy, self);
    DarlingWebKitTimerTarget *target = [[DarlingWebKitTimerTarget alloc] init];
    target.webView = self;
    _webTimer = [[NSTimer timerWithTimeInterval:1.0 / 30.0 target:target
        selector:@selector(tick:) userInfo:nil repeats:YES] retain];
    [target release];
    [[NSRunLoop mainRunLoop] addTimer:_webTimer forMode:NSRunLoopCommonModes];
}

- (void)dealloc
{
    [[NSNotificationCenter defaultCenter] removeObserver:self name:DarlingWebKitUserScriptsChanged object:nil];
    [[NSNotificationCenter defaultCenter] removeObserver:self name:DarlingWebKitMessageHandlersChanged object:nil];
    [_webTimer invalidate];
    [_webTimer release];
    if (_engine) {
        [_configuration.preferences removeObserver:self forKeyPath:@"minimumFontSize"
            context:&DarlingWebKitPreferencesContext];
        [_configuration.preferences removeObserver:self forKeyPath:@"javaScriptEnabled"
            context:&DarlingWebKitPreferencesContext];
        WebKitGTKDestroy(_engine);
    }
    [_webImage release];
    [_configuration release];
    [_customUserAgent release];
    [_pageURL release];
    [_pageTitle release];
    [_navigationDelegates release];
    [_UIDelegates release];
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
    if (_engine)
        WebKitGTKSetInspectable(_engine, inspectable);
}

- (CGFloat)pageZoom
{
    return _pageZoom;
}

- (void)setPageZoom:(CGFloat)zoom
{
    if (!isfinite(zoom) || zoom <= 0)
        [NSException raise:NSInvalidArgumentException format:@"Page zoom must be finite and positive"];
    if (zoom == _pageZoom)
        return;
    _pageZoom = zoom;
    if (_engine)
        WebKitGTKSetZoom(_engine, zoom, 0);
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
    if (_engine) {
        NSSize viewport = self.bounds.size;
        WebKitGTKResize(_engine, viewport.width, viewport.height);
    }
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
    NSRect bounds = self.bounds;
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

- (BOOL)performKeyEquivalent:(NSEvent *)event
{
    NSUInteger modifiers = event.modifierFlags & NSDeviceIndependentModifierFlagsMask;
    if (_engine && _inspectable && self.window.firstResponder == self
        && modifiers == (NSCommandKeyMask | NSAlternateKeyMask)
        && [[event.charactersIgnoringModifiers lowercaseString] isEqualToString:@"i"]) {
        WebKitGTKShowInspector(_engine);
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
        NSData *source = [script.source dataUsingEncoding:NSUTF8StringEncoding];
        const char *world = [[script _contentWorld] _engineName].UTF8String;
        size_t worldLength = world ? strlen(world) + 1 : 0;
        if (!source || source.length >= WebKitGTKMaxMessageSize || worldLength > WebKitGTKMaxMessageSize
            || payload.length + sizeof(WebKitGTKUserScriptInfo) + source.length + 1 + worldLength > WebKitGTKMaxMessageSize)
            return;
        WebKitGTKUserScriptInfo info = {
            .sourceLength = source.length + 1,
            .worldLength = worldLength,
            .atDocumentEnd = script.injectionTime == WKUserScriptInjectionTimeAtDocumentEnd,
            .mainFrameOnly = script.isForMainFrameOnly,
        };
        [payload appendBytes:&info length:sizeof(info)];
        [payload appendData:source];
        [payload appendBytes:&terminator length:1];
        if (worldLength)
            [payload appendBytes:world length:worldLength];
    }
    WebKitGTKSetUserScripts(_engine, payload.bytes, payload.length);
}

- (void)_updateWebContent
{
    WebKitGTKPoll(_engine, self.window != nil);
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
        [self setNeedsDisplay:YES];
    }
}

- (void)drawRect:(NSRect)dirtyRect
{
    [super drawRect:dirtyRect];
    [_webImage drawInRect:self.bounds fromRect:NSZeroRect operation:NSCompositeSourceOver fraction:1.0];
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
    });
}

@synthesize URL = _pageURL;
@synthesize title = _pageTitle;
@synthesize loading = _loading;
@synthesize estimatedProgress = _estimatedProgress;
@synthesize canGoBack = _canGoBack;
@synthesize canGoForward = _canGoForward;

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

- (BOOL)_requestPolicy:(WebKitGTKPolicyInfo)action tag:(uint32_t)tag URI:(const char *)uri
    detail:(const char *)detail headers:(const char *)bytes length:(size_t)headersLength
{
    id <WKNavigationDelegate> delegate = self.navigationDelegate;
    BOOL isResponse = action.kind == WebKitGTKResponsePolicy;
    SEL selector = isResponse ? @selector(webView:decidePolicyForNavigationResponse:decisionHandler:)
        : @selector(webView:decidePolicyForNavigationAction:decisionHandler:);
    if (![delegate respondsToSelector:selector])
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
        [self _deliverPolicy:navigation selector:selector tag:tag];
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
    [self _deliverPolicy:navigation selector:selector tag:tag];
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
        case WebKitGTKLoadErrorProcessTerminated:
            domain = WKErrorDomain;
            code = WKErrorWebContentProcessTerminated;
            break;
        }
        navigationError = [NSError errorWithDomain:domain code:code userInfo:info];
    }
    dispatch_async(dispatch_get_main_queue(), ^{
        id <WKNavigationDelegate> delegate = self.navigationDelegate;
        switch (event) {
        case WebKitGTKLoadDisconnected:
        case WebKitGTKLoadProcessTerminated:
            break;
        case WebKitGTKLoadStarted:
            if ([delegate respondsToSelector:@selector(webView:didStartProvisionalNavigation:)])
                [delegate webView:self didStartProvisionalNavigation:navigation];
            break;
        case WebKitGTKLoadRedirected:
            if ([delegate respondsToSelector:@selector(webView:didReceiveServerRedirectForProvisionalNavigation:)])
                [delegate webView:self didReceiveServerRedirectForProvisionalNavigation:navigation];
            break;
        case WebKitGTKLoadCommitted:
            if ([delegate respondsToSelector:@selector(webView:didCommitNavigation:)])
                [delegate webView:self didCommitNavigation:navigation];
            break;
        case WebKitGTKLoadFinished:
            if ([delegate respondsToSelector:@selector(webView:didFinishNavigation:)])
                [delegate webView:self didFinishNavigation:navigation];
            break;
        case WebKitGTKLoadProvisionalFailure:
        case WebKitGTKLoadFailure: {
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

- (WKNavigation *)loadRequest:(NSURLRequest *)request
{
    const char *uri = DarlingWebKitHostURL(request.URL).absoluteString.UTF8String;
    if (!_engine || !uri || ![request.HTTPMethod isEqualToString:@"GET"]
        || request.HTTPBody || request.HTTPBodyStream)
        return nil;

    NSDictionary *fields = request.allHTTPHeaderFields;
    if (!fields.count)
        return [self _navigate:WebKitGTKLoadURL text:uri baseURI:NULL];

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
    return [self _registerNavigation:WebKitGTKStartNavigation(_engine, WebKitGTKLoadURL, uri, strlen(uri) + 1,
        headers.bytes, headers.length)];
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
    while (!*finished && clock_gettime_nsec_np(CLOCK_MONOTONIC) < deadline) {
        WebKitGTKPoll(_engine, 0);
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

- (void)takeSnapshotWithConfiguration:(WKSnapshotConfiguration *)configuration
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
    };
    WebKitGTKTakeSnapshot(_engine, options, DarlingWebKitSnapshotFinished, [completionHandler copy]);
}

- (void)stopLoading
{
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
