#import <WebKit/WebView.h>

#include <math.h>

NSString *WebElementImageKey = @"WebElementImage";
NSString *WebElementLinkLabelKey = @"WebElementLinkLabel";
NSString *WebElementLinkTargetFrameKey = @"WebElementTargetFrame";
NSString *WebElementLinkTitleKey = @"WebElementLinkTitle";
NSString *WebElementLinkURLKey = @"WebElementLinkURL";

NSString *const WebViewDidChangeSelectionNotification = @"WebViewDidChangeSelectionNotification";
NSString *const WebViewProgressStartedNotification = @"WebViewProgressStartedNotification";
NSString *const WebViewProgressEstimateChangedNotification = @"WebViewProgressEstimateChangedNotification";
NSString *const WebViewProgressFinishedNotification = @"WebViewProgressFinishedNotification";

#ifdef DARLING_WEBKIT_APPKIT

#import <WebKit/WebFrame.h>
#import <WebKit/WebBackForwardList.h>
#import <WebKit/WebHistoryItem.h>
#import <WebKit/WebFrameLoadDelegate.h>
#import <WebKit/WKNavigationDelegate.h>
#import <WebKit/WKFindConfiguration.h>
#import <WebKit/WKWebView.h>

@interface WKWebView (DarlingLegacyWebView)
- (BOOL)_setLegacyTextEncodingName:(NSString *)name;
- (void)_setLegacyEditable:(BOOL)editable;
- (void)_setLegacyDrawsBackground:(BOOL)drawsBackground;
- (void)_setLegacyTextZoom:(CGFloat)zoom;
- (NSString *)_evaluateLegacyJavaScript:(NSString *)script;
- (BOOL)_findLegacyString:(NSString *)query configuration:(WKFindConfiguration *)configuration;
- (void)_loadAlternateHTMLString:(NSString *)string baseURL:(NSURL *)baseURL
    forUnreachableURL:(NSURL *)unreachableURL;
@end

@interface WebBackForwardList (DarlingHistory)
- (instancetype)_initWithBrowserHistory:(WKBackForwardList *)history;
@end

@interface WebHistoryItem (DarlingHistory)
- (WKBackForwardListItem *)_browserItem;
@end

@interface WebView () <WKNavigationDelegate>
- (WKWebView *)_browserView;
@end

@interface WebFrame ()
- (instancetype)_initWithName:(NSString *)name webView:(WebView *)webView;
- (void)_detach;
@end

@implementation WebFrame

@synthesize name = _name;
@synthesize webView = _webView;

- (instancetype)_initWithName:(NSString *)name webView:(WebView *)webView
{
    self = [super init];
    if (self) {
        _name = [name copy];
        _webView = webView;
    }
    return self;
}

- (void)_detach
{
    _webView = nil;
}

- (void)dealloc
{
    [_name release];
    [super dealloc];
}

- (WebFrame *)parentFrame
{
    return nil;
}

- (NSArray *)childFrames
{
    return @[];
}

- (WebFrame *)findFrameNamed:(NSString *)name
{
    if ([name isEqualToString:_name] || [name isEqualToString:@"_self"]
        || [name isEqualToString:@"_top"] || [name isEqualToString:@"_parent"])
        return self;
    return nil;
}

- (void)loadRequest:(NSURLRequest *)request
{
    [[_webView _browserView] loadRequest:request];
}

- (void)loadData:(NSData *)data MIMEType:(NSString *)MIMEType
    textEncodingName:(NSString *)encoding baseURL:(NSURL *)baseURL
{
    [[_webView _browserView] loadData:data MIMEType:MIMEType characterEncodingName:encoding baseURL:baseURL];
}

- (void)loadHTMLString:(NSString *)string baseURL:(NSURL *)baseURL
{
    [[_webView _browserView] loadHTMLString:string baseURL:baseURL];
}

- (void)loadAlternateHTMLString:(NSString *)string baseURL:(NSURL *)baseURL
    forUnreachableURL:(NSURL *)unreachableURL
{
    [[_webView _browserView] _loadAlternateHTMLString:string baseURL:baseURL forUnreachableURL:unreachableURL];
}

- (void)reload
{
    [_webView reload:nil];
}

- (void)stopLoading
{
    [_webView stopLoading:nil];
}

@end

static char WebViewBrowserStateContext;

static NSArray *WebViewObservedStateKeys(void)
{
    return @[@"loading", @"estimatedProgress", @"title"];
}

@implementation WebView

@synthesize mainFrame = _mainFrame;
@synthesize groupName = _groupName;
@synthesize frameLoadDelegate = _frameLoadDelegate;

- (void)_initializeFrameNamed:(NSString *)name groupName:(NSString *)groupName
{
    _groupName = [groupName copy];
    _textSizeMultiplier = 1.0f;
    _drawsBackground = YES;
    _mainFrame = [[WebFrame alloc] _initWithName:name webView:self];
    _browserView = [[WKWebView alloc] initWithFrame:self.bounds];
    _browserView.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    _browserView.navigationDelegate = self;
    for (NSString *key in WebViewObservedStateKeys())
        [_browserView addObserver:self forKeyPath:key options:NSKeyValueObservingOptionNew
            context:&WebViewBrowserStateContext];
    [self addSubview:_browserView];
}

- (instancetype)initWithFrame:(NSRect)frame
{
    return [self initWithFrame:frame frameName:nil groupName:nil];
}

- (instancetype)initWithFrame:(NSRect)frame frameName:(NSString *)frameName groupName:(NSString *)groupName
{
    self = [super initWithFrame:frame];
    if (self)
        [self _initializeFrameNamed:frameName groupName:groupName];
    return self;
}

- (instancetype)initWithCoder:(NSCoder *)coder
{
    self = [super initWithCoder:coder];
    if (self)
        [self _initializeFrameNamed:nil groupName:nil];
    return self;
}

- (void)_stopObservingBrowser
{
    for (NSString *key in WebViewObservedStateKeys())
        [_browserView removeObserver:self forKeyPath:key];
    _browserView.navigationDelegate = nil;
}

- (void)dealloc
{
    [self _stopObservingBrowser];
    [_browserView release];
    [_mainFrame _detach];
    [_mainFrame release];
    [_backForwardList release];
    [_groupName release];
    [_customTextEncodingName release];
    [super dealloc];
}

- (WKWebView *)_browserView
{
    return _browserView;
}

- (NSString *)customUserAgent
{
    return _browserView.customUserAgent;
}

- (void)setCustomUserAgent:(NSString *)value
{
    _browserView.customUserAgent = value;
}

- (NSString *)customTextEncodingName
{
    return _customTextEncodingName;
}

- (void)setCustomTextEncodingName:(NSString *)name
{
    if (!name.length)
        name = nil;
    if (_customTextEncodingName == name || [_customTextEncodingName isEqualToString:name])
        return;
    if (![_browserView _setLegacyTextEncodingName:name])
        return;

    NSString *copy = [name copy];
    [_customTextEncodingName release];
    _customTextEncodingName = copy;
}

- (BOOL)isEditable
{
    return _editable;
}

- (void)setEditable:(BOOL)editable
{
    if (_editable == editable)
        return;
    _editable = editable;
    [_browserView _setLegacyEditable:editable];
}

- (BOOL)drawsBackground
{
    return _drawsBackground;
}

- (void)setDrawsBackground:(BOOL)drawsBackground
{
    if (_drawsBackground == drawsBackground)
        return;
    _drawsBackground = drawsBackground;
    [_browserView _setLegacyDrawsBackground:drawsBackground];
}

- (NSString *)mainFrameURL
{
    return _browserView.URL.absoluteString;
}

- (void)setMainFrameURL:(NSString *)string
{
    NSURL *url = string ? [NSURL URLWithString:string] : nil;
    if (url)
        [_mainFrame loadRequest:[NSURLRequest requestWithURL:url]];
}

- (void)takeStringURLFrom:(id)sender
{
    if (![sender respondsToSelector:@selector(stringValue)])
        return;

    NSString *value = [sender stringValue];
    if (![value isKindOfClass:[NSString class]])
        return;

    NSString *urlString = [value stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]];
    if (urlString.length)
        self.mainFrameURL = urlString;
}

- (NSString *)mainFrameTitle
{
    return _browserView.title;
}

- (BOOL)isLoading
{
    return _browserView.isLoading;
}

- (double)estimatedProgress
{
    return _browserView.estimatedProgress;
}

- (BOOL)canGoBack
{
    return _browserView.canGoBack;
}

- (BOOL)canGoForward
{
    return _browserView.canGoForward;
}

- (WebBackForwardList *)backForwardList
{
    if (!_backForwardList && _browserView)
        _backForwardList = [[WebBackForwardList alloc] _initWithBrowserHistory:_browserView.backForwardList];
    return _backForwardList;
}

- (BOOL)goToBackForwardItem:(WebHistoryItem *)item
{
    return [_browserView goToBackForwardListItem:[item _browserItem]] != nil;
}

- (BOOL)goBack
{
    return [_browserView goBack] != nil;
}

- (BOOL)goForward
{
    return [_browserView goForward] != nil;
}

- (IBAction)goBack:(id)sender
{
    [self goBack];
}

- (IBAction)goForward:(id)sender
{
    [self goForward];
}

- (IBAction)reload:(id)sender
{
    [_browserView reload];
}

- (IBAction)reloadFromOrigin:(id)sender
{
    [_browserView reloadFromOrigin];
}

- (IBAction)stopLoading:(id)sender
{
    [_browserView stopLoading];
}

- (BOOL)searchFor:(NSString *)string direction:(BOOL)forward caseSensitive:(BOOL)caseSensitive wrap:(BOOL)wrap
{
    WKFindConfiguration *configuration = [[[WKFindConfiguration alloc] init] autorelease];
    configuration.backwards = !forward;
    configuration.caseSensitive = caseSensitive;
    configuration.wraps = wrap;
    return [_browserView _findLegacyString:string configuration:configuration];
}

- (NSString *)stringByEvaluatingJavaScriptFromString:(NSString *)script
{
    return [_browserView _evaluateLegacyJavaScript:script] ?: @"";
}

static const float WebViewTextZoomStep = 1.2f;

- (float)textSizeMultiplier
{
    return _textSizeMultiplier;
}

- (void)setTextSizeMultiplier:(float)multiplier
{
    if (!isfinite(multiplier) || multiplier <= 0)
        [NSException raise:NSInvalidArgumentException format:@"Text size multiplier must be finite and positive"];
    if (_textSizeMultiplier == multiplier)
        return;
    _textSizeMultiplier = multiplier;
    [_browserView _setLegacyTextZoom:multiplier];
}

- (BOOL)canMakeTextLarger
{
    return _browserView && _textSizeMultiplier * WebViewTextZoomStep < 3.0f;
}

- (BOOL)canMakeTextSmaller
{
    return _browserView && _textSizeMultiplier / WebViewTextZoomStep > 0.5f;
}

- (BOOL)canMakeTextStandardSize
{
    return _browserView && _textSizeMultiplier != 1.0f;
}

- (void)makeTextLarger:(id)sender
{
    if (self.canMakeTextLarger)
        self.textSizeMultiplier *= WebViewTextZoomStep;
}

- (void)makeTextSmaller:(id)sender
{
    if (self.canMakeTextSmaller)
        self.textSizeMultiplier /= WebViewTextZoomStep;
}

- (void)makeTextStandardSize:(id)sender
{
    if (self.canMakeTextStandardSize)
        self.textSizeMultiplier = 1.0f;
}

- (BOOL)validateUserInterfaceItem:(id<NSValidatedUserInterfaceItem>)item
{
    SEL action = item.action;
    if (action == @selector(makeTextLarger:))
        return self.canMakeTextLarger;
    if (action == @selector(makeTextSmaller:))
        return self.canMakeTextSmaller;
    if (action == @selector(makeTextStandardSize:))
        return self.canMakeTextStandardSize;
    return YES;
}

- (void)close
{
    _frameLoadDelegate = nil;
    [self _stopObservingBrowser];
    [_browserView removeFromSuperview];
    [_browserView release];
    _browserView = nil;
    [_customTextEncodingName release];
    _customTextEncodingName = nil;
    [_backForwardList release];
    _backForwardList = nil;
    [_mainFrame _detach];
}

- (void)observeValueForKeyPath:(NSString *)key ofObject:(id)object change:(NSDictionary *)change
    context:(void *)context
{
    if (context != &WebViewBrowserStateContext) {
        [super observeValueForKeyPath:key ofObject:object change:change context:context];
        return;
    }

    NSString *notification = nil;
    if ([key isEqualToString:@"loading"]) {
        notification = _browserView.isLoading ? WebViewProgressStartedNotification
            : WebViewProgressFinishedNotification;
    } else if ([key isEqualToString:@"estimatedProgress"]) {
        notification = WebViewProgressEstimateChangedNotification;
    } else if ([key isEqualToString:@"title"]) {
        NSString *title = _browserView.title;
        if (title && [_frameLoadDelegate respondsToSelector:@selector(webView:didReceiveTitle:forFrame:)])
            [_frameLoadDelegate webView:self didReceiveTitle:title forFrame:_mainFrame];
    }

    if (notification)
        [[NSNotificationCenter defaultCenter] postNotificationName:notification object:self];
}

- (void)webView:(WKWebView *)view didStartProvisionalNavigation:(WKNavigation *)navigation
{
    if ([_frameLoadDelegate respondsToSelector:@selector(webView:didStartProvisionalLoadForFrame:)])
        [_frameLoadDelegate webView:self didStartProvisionalLoadForFrame:_mainFrame];
}

- (void)webView:(WKWebView *)view didReceiveServerRedirectForProvisionalNavigation:(WKNavigation *)navigation
{
    if ([_frameLoadDelegate respondsToSelector:@selector(webView:didReceiveServerRedirectForProvisionalLoadForFrame:)])
        [_frameLoadDelegate webView:self didReceiveServerRedirectForProvisionalLoadForFrame:_mainFrame];
}

- (void)webView:(WKWebView *)view didCommitNavigation:(WKNavigation *)navigation
{
    if ([_frameLoadDelegate respondsToSelector:@selector(webView:didCommitLoadForFrame:)])
        [_frameLoadDelegate webView:self didCommitLoadForFrame:_mainFrame];
}

- (void)webView:(WKWebView *)view didFinishNavigation:(WKNavigation *)navigation
{
    if ([_frameLoadDelegate respondsToSelector:@selector(webView:didFinishLoadForFrame:)])
        [_frameLoadDelegate webView:self didFinishLoadForFrame:_mainFrame];
}

- (void)webView:(WKWebView *)view didFailProvisionalNavigation:(WKNavigation *)navigation withError:(NSError *)error
{
    if ([_frameLoadDelegate respondsToSelector:@selector(webView:didFailProvisionalLoadWithError:forFrame:)])
        [_frameLoadDelegate webView:self didFailProvisionalLoadWithError:error forFrame:_mainFrame];
}

- (void)webView:(WKWebView *)view didFailNavigation:(WKNavigation *)navigation withError:(NSError *)error
{
    if ([_frameLoadDelegate respondsToSelector:@selector(webView:didFailLoadWithError:forFrame:)])
        [_frameLoadDelegate webView:self didFailLoadWithError:error forFrame:_mainFrame];
}

@end

#endif
