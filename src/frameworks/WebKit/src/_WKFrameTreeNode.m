#import "WKFrameTreePrivate.h"

@implementation _WKFrameTreeNode

@synthesize info = _info, childFrames = _childFrames;

- (instancetype)_initWithTree:(NSDictionary *)tree webView:(WKWebView *)view mainFrame:(BOOL)mainFrame
{
    self = [super init];
    if (self) {
        NSString *address = tree[@"url"];
        NSURL *url = [address isKindOfClass:[NSString class]] ? [NSURL URLWithString:address] : nil;
        NSURLRequest *request = url ? [NSURLRequest requestWithURL:url] : nil;
        _info = [[WKFrameInfo alloc] _initWithRequest:request webView:view mainFrame:mainFrame];
        NSMutableArray *children = [NSMutableArray array];
        for (NSDictionary *entry in tree[@"children"]) {
            _WKFrameTreeNode *child = [[_WKFrameTreeNode alloc] _initWithTree:entry webView:view mainFrame:NO];
            [children addObject:child];
            [child release];
        }
        _childFrames = [children copy];
    }
    return self;
}

- (void)dealloc
{
    [_info release];
    [_childFrames release];
    [super dealloc];
}

@end
