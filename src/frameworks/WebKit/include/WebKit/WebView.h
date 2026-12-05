#pragma once

#import <AppKit/NSView.h>
#import <AppKit/NSUserInterfaceValidation.h>

extern NSString *WebElementImageKey;
extern NSString *WebElementLinkLabelKey;
extern NSString *WebElementLinkTargetFrameKey;
extern NSString *WebElementLinkTitleKey;
extern NSString *WebElementLinkURLKey;

extern NSString *const WebViewDidChangeSelectionNotification;
extern NSString *const WebViewProgressStartedNotification;
extern NSString *const WebViewProgressEstimateChangedNotification;
extern NSString *const WebViewProgressFinishedNotification;

@class WebFrame;
@class WebBackForwardList;
@class WebHistoryItem;
@class WKWebView;
@protocol WebFrameLoadDelegate;

@interface WebView : NSView <NSUserInterfaceValidations> {
@private
    WKWebView *_browserView;
    WebFrame *_mainFrame;
    WebBackForwardList *_backForwardList;
    id <WebFrameLoadDelegate> _frameLoadDelegate;
    NSString *_groupName;
    NSString *_customTextEncodingName;
    float _textSizeMultiplier;
    BOOL _drawsBackground;
    BOOL _editable;
}

- (instancetype)initWithFrame:(NSRect)frame frameName:(NSString *)frameName groupName:(NSString *)groupName;
@property (nonatomic, readonly) WebFrame *mainFrame;
@property (nonatomic, copy) NSString *groupName;
@property (nonatomic, assign) id <WebFrameLoadDelegate> frameLoadDelegate;
@property (nonatomic, copy) NSString *customUserAgent;
@property (nonatomic, copy) NSString *customTextEncodingName;
@property (nonatomic, copy) NSString *mainFrameURL;
- (IBAction)takeStringURLFrom:(id)sender;
@property (nonatomic) BOOL drawsBackground;
@property (nonatomic, getter=isEditable) BOOL editable;
@property (nonatomic, readonly, copy) NSString *mainFrameTitle;
@property (nonatomic, readonly, getter=isLoading) BOOL loading;
@property (nonatomic, readonly) double estimatedProgress;
@property (nonatomic, readonly) BOOL canGoBack;
@property (nonatomic, readonly) BOOL canGoForward;

@property (nonatomic, readonly) WebBackForwardList *backForwardList;
- (BOOL)goToBackForwardItem:(WebHistoryItem *)item;
- (BOOL)goBack;
- (BOOL)goForward;
- (IBAction)goBack:(id)sender;
- (IBAction)goForward:(id)sender;
- (IBAction)reload:(id)sender;
- (IBAction)reloadFromOrigin:(id)sender;
- (IBAction)stopLoading:(id)sender;
@property (nonatomic) float textSizeMultiplier;
@property (nonatomic, readonly) BOOL canMakeTextLarger;
@property (nonatomic, readonly) BOOL canMakeTextSmaller;
@property (nonatomic, readonly) BOOL canMakeTextStandardSize;
- (IBAction)makeTextLarger:(id)sender;
- (IBAction)makeTextSmaller:(id)sender;
- (IBAction)makeTextStandardSize:(id)sender;
- (void)close;
- (BOOL)searchFor:(NSString *)string direction:(BOOL)forward caseSensitive:(BOOL)caseSensitive wrap:(BOOL)wrap;
- (NSString *)stringByEvaluatingJavaScriptFromString:(NSString *)script;

@end
