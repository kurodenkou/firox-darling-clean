#pragma once

#import <Foundation/Foundation.h>

@class WebView;

@interface WebFrame : NSObject {
@private
    WebView *_webView;
    NSString *_name;
}

@property (nonatomic, readonly, copy) NSString *name;
@property (nonatomic, readonly) WebView *webView;
@property (nonatomic, readonly) WebFrame *parentFrame;
@property (nonatomic, readonly, copy) NSArray *childFrames;

- (WebFrame *)findFrameNamed:(NSString *)name;
- (void)loadRequest:(NSURLRequest *)request;
- (void)loadData:(NSData *)data MIMEType:(NSString *)MIMEType
    textEncodingName:(NSString *)encoding baseURL:(NSURL *)baseURL;
- (void)loadHTMLString:(NSString *)string baseURL:(NSURL *)baseURL;
- (void)loadAlternateHTMLString:(NSString *)string baseURL:(NSURL *)baseURL
    forUnreachableURL:(NSURL *)unreachableURL;
- (void)reload;
- (void)stopLoading;

@end
