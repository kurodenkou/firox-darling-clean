#ifndef DARLING_WKDOWNLOAD_H
#define DARLING_WKDOWNLOAD_H

#import <Foundation/Foundation.h>

@class WKWebView, WKDownload;

@protocol WKDownloadDelegate <NSObject>
- (void)download:(WKDownload *)download decideDestinationUsingResponse:(NSURLResponse *)response
 suggestedFilename:(NSString *)filename completionHandler:(void (^)(NSURL *destination))completionHandler;
@optional
- (void)downloadDidFinish:(WKDownload *)download;
- (void)download:(WKDownload *)download didFailWithError:(NSError *)error resumeData:(NSData *)resumeData;
@end

@interface WKDownload : NSObject {
@private
    WKWebView *_webView;
    NSURLRequest *_originalRequest;
    NSURLSessionDownloadTask *_task;
    NSURL *_stagedFile;
    id<WKDownloadDelegate> _delegate;
    BOOL _cancelled;
}
@property (readonly) WKWebView *webView;
@property (readonly, copy) NSURLRequest *originalRequest;
@property (assign) id<WKDownloadDelegate> delegate;
- (void)cancel:(void (^)(NSData *resumeData))completionHandler;
@end

#endif
