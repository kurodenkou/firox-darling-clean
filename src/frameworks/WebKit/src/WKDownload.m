#import "WKDownloadPrivate.h"
#import <dispatch/dispatch.h>
#include <errno.h>

@implementation WKDownload

@synthesize webView = _webView, originalRequest = _originalRequest, delegate = _delegate;

- (instancetype)_initWithWebView:(WKWebView *)view request:(NSURLRequest *)request
{
    self = [super init];
    if (self) {
        _webView = [view retain];
        _originalRequest = [request copy];
    }
    return self;
}

- (void)dealloc
{
    [self _removeStagedFile];
    [_task release];
    [_originalRequest release];
    [_webView release];
    [super dealloc];
}

- (void)_removeStagedFile
{
    if (_stagedFile) {
        [[NSFileManager defaultManager] removeItemAtURL:_stagedFile error:NULL];
        [_stagedFile release];
        _stagedFile = nil;
    }
}

- (void)cancel:(void (^)(NSData *))completionHandler
{
    _cancelled = YES;
    [_task cancel];
    [self _removeStagedFile];
    if (completionHandler)
        dispatch_async(dispatch_get_main_queue(), ^{ completionHandler(nil); });
}

- (void)_notifyFailure:(NSError *)error
{
    if (!_cancelled && [_delegate respondsToSelector:@selector(download:didFailWithError:resumeData:)])
        [_delegate download:self didFailWithError:error resumeData:nil];
}

- (void)_deliverFile:(NSURL *)file response:(NSURLResponse *)response
{
    NSFileManager *manager = [NSFileManager defaultManager];
    if (_cancelled || ![_delegate respondsToSelector:@selector(download:decideDestinationUsingResponse:suggestedFilename:completionHandler:)]) {
        [manager removeItemAtURL:file error:NULL];
        return;
    }
    NSString *filename = [response suggestedFilename] ?: @"download";
    _stagedFile = [file retain];
    [_delegate download:self decideDestinationUsingResponse:response suggestedFilename:filename
       completionHandler:^(NSURL *destination) {
        dispatch_async(dispatch_get_main_queue(), ^{
            if (_stagedFile == nil)
                return;
            NSError *error = nil;
            BOOL moved = !_cancelled && [destination isFileURL] &&
                         [manager moveItemAtURL:file toURL:destination error:&error];
            if (!moved && [[error domain] isEqualToString:NSPOSIXErrorDomain] && [error code] == EXDEV)
                moved = [manager copyItemAtURL:file toURL:destination error:&error];
            [self _removeStagedFile];
            if (!moved) {
                [self _notifyFailure:error ?: [NSError errorWithDomain:NSURLErrorDomain
                                                                 code:NSURLErrorCancelled userInfo:nil]];
            } else if ([_delegate respondsToSelector:@selector(downloadDidFinish:)]) {
                [_delegate downloadDidFinish:self];
            }
        });
    }];
}

- (void)_startWithResumeData:(NSData *)resumeData
{
    if (_cancelled)
        return;
    void (^completion)(NSURL *, NSURLResponse *, NSError *) = ^(NSURL *location, NSURLResponse *response, NSError *error) {
        NSURL *file = nil;
        if (location && !error) {
            // NSURLSession removes its temporary file when this callback returns.
            NSString *name = [[NSProcessInfo processInfo] globallyUniqueString];
            file = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:name]];
            if (![[NSFileManager defaultManager] moveItemAtURL:location toURL:file error:&error])
                file = nil;
        }
        dispatch_async(dispatch_get_main_queue(), ^{
            [_task release];
            _task = nil;
            if (file)
                [self _deliverFile:file response:response];
            else
                [self _notifyFailure:error ?: [NSError errorWithDomain:NSURLErrorDomain
                                                                   code:NSURLErrorUnknown userInfo:nil]];
        });
    };
    NSURLSession *session = [NSURLSession sharedSession];
    _task = [(resumeData ? [session downloadTaskWithResumeData:resumeData completionHandler:completion] :
                           [session downloadTaskWithRequest:_originalRequest completionHandler:completion]) retain];
    if (_task)
        [_task resume];
    else
        completion(nil, nil, nil);
}

@end
