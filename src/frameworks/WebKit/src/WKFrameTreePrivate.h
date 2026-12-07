#import <WebKit/_WKFrameTreeNode.h>

@interface WKFrameInfo (DarlingFrameTree)
- (instancetype)_initWithRequest:(NSURLRequest *)request webView:(WKWebView *)view mainFrame:(BOOL)mainFrame;
@end

@interface _WKFrameTreeNode (DarlingFrameTree)
- (instancetype)_initWithTree:(NSDictionary *)tree webView:(WKWebView *)view mainFrame:(BOOL)mainFrame;
@end
