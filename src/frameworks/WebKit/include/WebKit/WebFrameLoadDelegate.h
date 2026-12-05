#pragma once

#import <Foundation/Foundation.h>

@class WebFrame;
@class WebView;

@protocol WebFrameLoadDelegate <NSObject>
@optional
- (void)webView:(WebView *)view didStartProvisionalLoadForFrame:(WebFrame *)frame;
- (void)webView:(WebView *)view didReceiveServerRedirectForProvisionalLoadForFrame:(WebFrame *)frame;
- (void)webView:(WebView *)view didCommitLoadForFrame:(WebFrame *)frame;
- (void)webView:(WebView *)view didFinishLoadForFrame:(WebFrame *)frame;
- (void)webView:(WebView *)view didFailProvisionalLoadWithError:(NSError *)error forFrame:(WebFrame *)frame;
- (void)webView:(WebView *)view didFailLoadWithError:(NSError *)error forFrame:(WebFrame *)frame;
- (void)webView:(WebView *)view didReceiveTitle:(NSString *)title forFrame:(WebFrame *)frame;
@end
