#import <WebKit/WKDownload.h>

@interface WKDownload (DarlingDownload)
- (instancetype)_initWithWebView:(WKWebView *)view request:(NSURLRequest *)request;
- (void)_startWithResumeData:(NSData *)resumeData;
@end
