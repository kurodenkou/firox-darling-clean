#import <AppKit/AppKit.h>
#import <WebKit/WebFrame.h>
#import <WebKit/WebBackForwardList.h>
#import <WebKit/WebHistoryItem.h>
#import <WebKit/WebFrameLoadDelegate.h>
#import <WebKit/WebView.h>

#include <math.h>
#include <stdio.h>

@interface LegacyLoadDelegate : NSObject <WebFrameLoadDelegate> {
@public
    unsigned stage;
    BOOL failed;
    NSURL *failedURL;
    BOOL displayedReplacement;
    BOOL checkingHistory;
    BOOL progressStarted;
    BOOL progressChanged;
    BOOL progressFinished;
    BOOL receivedTitle;
}
@end

@implementation LegacyLoadDelegate

- (void)progressNotification:(NSNotification *)notification
{
    WebView *view = notification.object;
    failed |= ![view isKindOfClass:[WebView class]] || notification.userInfo != nil;
    if ([notification.name isEqualToString:WebViewProgressStartedNotification])
        progressStarted |= view.isLoading;
    else if ([notification.name isEqualToString:WebViewProgressEstimateChangedNotification])
        progressChanged |= progressStarted && view.estimatedProgress > 0;
    else if ([notification.name isEqualToString:WebViewProgressFinishedNotification])
        progressFinished |= progressStarted && !view.isLoading;
}

- (void)webView:(WebView *)view didReceiveTitle:(NSString *)title forFrame:(WebFrame *)frame
{
    receivedTitle |= frame == view.mainFrame && [title isEqualToString:@"Legacy Darling WebKit"];
}

- (void)webView:(WebView *)view didStartProvisionalLoadForFrame:(WebFrame *)frame
{
    failed |= stage != 0 || frame != view.mainFrame;
    stage = 1;
}

- (void)webView:(WebView *)view didCommitLoadForFrame:(WebFrame *)frame
{
    failed |= stage != 1 || frame != view.mainFrame;
    stage = 2;
}

- (void)webView:(WebView *)view didFinishLoadForFrame:(WebFrame *)frame
{
    failed |= stage != 2 || frame != view.mainFrame;
    stage = 3;
    if (checkingHistory)
        return;
    if (failedURL) {
        displayedReplacement = YES;
        return;
    }
    failed |= !view.drawsBackground;
    view.drawsBackground = NO;
    failed |= view.drawsBackground;
    view.drawsBackground = YES;
    failed |= !view.drawsBackground;
    NSString *editableRoot = @"document.body.isContentEditable";
    failed |= view.isEditable || ![[view stringByEvaluatingJavaScriptFromString:editableRoot] isEqualToString:@"false"];
    view.editable = YES;
    failed |= !view.isEditable || ![[view stringByEvaluatingJavaScriptFromString:editableRoot] isEqualToString:@"true"];
    NSString *insertText = @"(() => { const p = document.body.appendChild(document.createElement('p'));"
        " p.textContent = 'Original'; const selection = getSelection(); selection.selectAllChildren(p);"
        " document.execCommand('insertText', false, 'Edited');"
        " const text = p.textContent; p.remove(); selection.removeAllRanges(); return text; })()";
    failed |= ![[view stringByEvaluatingJavaScriptFromString:insertText] isEqualToString:@"Edited"];
    view.editable = NO;
    failed |= view.isEditable || ![[view stringByEvaluatingJavaScriptFromString:editableRoot] isEqualToString:@"false"];
    failed |= ![[view stringByEvaluatingJavaScriptFromString:insertText] isEqualToString:@"Original"];
    failed |= ![view searchFor:@"findthisword" direction:YES caseSensitive:NO wrap:YES];
    failed |= [view searchFor:@"findthisword" direction:NO caseSensitive:YES wrap:NO];
    failed |= [view searchFor:@"" direction:YES caseSensitive:NO wrap:YES];
    failed |= ![[view stringByEvaluatingJavaScriptFromString:@"document.title"]
        isEqualToString:@"Legacy Darling WebKit"];
    failed |= ![[view stringByEvaluatingJavaScriptFromString:@"6 * 7"] isEqualToString:@"42"];
    failed |= ![[view stringByEvaluatingJavaScriptFromString:@"true"] isEqualToString:@"true"];
    failed |= ![[view stringByEvaluatingJavaScriptFromString:@"Infinity"] isEqualToString:@"Infinity"];
    NSString *withNul = [view stringByEvaluatingJavaScriptFromString:@"'a\\0b'"];
    failed |= withNul.length != 3 || [withNul characterAtIndex:1] != 0;
    failed |= ![[view stringByEvaluatingJavaScriptFromString:@"({answer: 42})"] isEqualToString:@""];
    failed |= ![[view stringByEvaluatingJavaScriptFromString:@"throw new Error('test')"] isEqualToString:@""];

    NSString *textWidth = @"document.querySelector('span').getBoundingClientRect().width";
    NSString *viewportWidth = @"innerWidth";
    double standardWidth = [[view stringByEvaluatingJavaScriptFromString:textWidth] doubleValue];
    NSString *standardViewport = [view stringByEvaluatingJavaScriptFromString:viewportWidth];
    failed |= standardWidth <= 0 || standardViewport.integerValue <= 0;
    failed |= view.textSizeMultiplier != 1.0f || view.canMakeTextStandardSize;
    NSMenuItem *resetTextSize = [[[NSMenuItem alloc] initWithTitle:@"Actual Size"
        action:@selector(makeTextStandardSize:) keyEquivalent:@""] autorelease];
    failed |= [view validateUserInterfaceItem:resetTextSize];
    [view makeTextLarger:nil];
    failed |= !view.canMakeTextStandardSize || fabsf(view.textSizeMultiplier - 1.2f) > 0.001f;
    failed |= ![view validateUserInterfaceItem:resetTextSize];
    failed |= [[view stringByEvaluatingJavaScriptFromString:textWidth] doubleValue] <= standardWidth;
    failed |= ![[view stringByEvaluatingJavaScriptFromString:viewportWidth] isEqualToString:standardViewport];
    [view makeTextSmaller:nil];
    failed |= fabsf(view.textSizeMultiplier - 1.0f) > 0.001f;
    view.textSizeMultiplier = 0.6f;
    failed |= view.canMakeTextSmaller;
    view.textSizeMultiplier = 2.9f;
    failed |= view.canMakeTextLarger;
    [view makeTextStandardSize:nil];
    failed |= view.textSizeMultiplier != 1.0f || view.canMakeTextStandardSize;
    failed |= fabs([[view stringByEvaluatingJavaScriptFromString:textWidth] doubleValue] - standardWidth) > 0.5;
}

- (void)webView:(WebView *)view didFailProvisionalLoadWithError:(NSError *)error forFrame:(WebFrame *)frame
{
    failed |= !failedURL || !error || stage != 1 || frame != view.mainFrame;
    failed |= ![error.domain isEqualToString:NSURLErrorDomain] || error.code != NSURLErrorFileDoesNotExist
        || ![error.userInfo[NSURLErrorFailingURLErrorKey] isEqual:failedURL]
        || ![error.userInfo[NSURLErrorFailingURLStringErrorKey] isEqual:failedURL.absoluteString];
    if (!failedURL)
        return;
    stage = 0;
    [frame loadAlternateHTMLString:@"<title>Replacement page</title><a href='retry.html'>Retry</a>"
        baseURL:[NSURL URLWithString:@"https://example.invalid/help/"] forUnreachableURL:failedURL];
}

@end

static BOOL waitForTitle(WebView *view, LegacyLoadDelegate *delegate, NSString *title)
{
    NSDate *deadline = [NSDate dateWithTimeIntervalSinceNow:5];
    while (delegate->stage != 3 || ![view.mainFrameTitle isEqualToString:title]) {
        if ([deadline timeIntervalSinceNow] <= 0)
            return NO;
        [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
    }
    return YES;
}

int main(int argc, char **argv)
{
    @autoreleasepool {
        [NSApplication sharedApplication];
        NSRect rect = NSMakeRect(0, 0, 320, 240);
        WebView *view = [[WebView alloc] initWithFrame:rect frameName:@"main" groupName:@"Smoke"];
        NSWindow *window = [[NSWindow alloc] initWithContentRect:rect
            styleMask:NSTitledWindowMask backing:NSBackingStoreBuffered defer:NO];
        window.contentView = view;
        [window orderFront:nil];

        LegacyLoadDelegate *delegate = [[LegacyLoadDelegate alloc] init];
        view.frameLoadDelegate = delegate;
        NSNotificationCenter *notifications = [NSNotificationCenter defaultCenter];
        for (NSString *name in @[WebViewProgressStartedNotification, WebViewProgressEstimateChangedNotification,
            WebViewProgressFinishedNotification])
            [notifications addObserver:delegate selector:@selector(progressNotification:) name:name object:view];
        WebFrame *frame = [view.mainFrame retain];
        BOOL framePassed = frame.webView == view && [frame findFrameNamed:@"main"] == frame
            && [view.groupName isEqualToString:@"Smoke"];
        NSData *document = [@"<title>Legacy Darling WebKit</title><p><span>FindThisWord</span></p>" dataUsingEncoding:NSUTF16LittleEndianStringEncoding];
        [frame loadData:document MIMEType:@"text/html" textEncodingName:@"UTF-16LE" baseURL:nil];

        NSDate *deadline = [NSDate dateWithTimeIntervalSinceNow:20];
        while ((delegate->stage != 3 || ![view.mainFrameTitle isEqualToString:@"Legacy Darling WebKit"])
            && [deadline timeIntervalSinceNow] > 0)
            [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];

        BOOL loaded = !delegate->failed && delegate->stage == 3
            && [view.mainFrameTitle isEqualToString:@"Legacy Darling WebKit"];
        delegate->checkingHistory = YES;
        delegate->stage = 0;
        [frame reload];
        BOOL inlineReloaded = waitForTitle(view, delegate, @"Legacy Darling WebKit")
            && [[view stringByEvaluatingJavaScriptFromString:@"document.querySelector('span').textContent"]
                isEqualToString:@"FindThisWord"];
        delegate->checkingHistory = NO;
        delegate->failedURL = [NSURL fileURLWithPath:[NSTemporaryDirectory()
            stringByAppendingPathComponent:[[NSUUID UUID] UUIDString]]];
        delegate->stage = 0;
        [frame loadRequest:[NSURLRequest requestWithURL:delegate->failedURL]];
        deadline = [NSDate dateWithTimeIntervalSinceNow:10];
        while ((delegate->stage != 3 || ![view.mainFrameTitle isEqualToString:@"Replacement page"])
            && [deadline timeIntervalSinceNow] > 0)
            [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
        BOOL replacement = !delegate->failed && delegate->displayedReplacement
            && [view.mainFrameTitle isEqualToString:@"Replacement page"]
            && [view.mainFrameURL isEqualToString:delegate->failedURL.absoluteString]
            && [[view stringByEvaluatingJavaScriptFromString:@"document.querySelector('a').href"]
                isEqualToString:@"https://example.invalid/help/retry.html"];
        BOOL historyPassed = YES;
        {
            delegate->failedURL = nil;
            delegate->checkingHistory = YES;
            WebBackForwardList *history = view.backForwardList;
            WebHistoryItem *first = nil;
            NSTextField *addressField = [[[NSTextField alloc] initWithFrame:NSZeroRect] autorelease];
            NSString *base = argc > 1 ? [NSString stringWithUTF8String:argv[1]] : nil;
            NSFileManager *files = [NSFileManager defaultManager];
            NSString *directory = [NSTemporaryDirectory() stringByAppendingPathComponent:[[NSUUID UUID] UUIDString]];
            if (!base)
                historyPassed = [files createDirectoryAtPath:directory withIntermediateDirectories:YES attributes:nil error:NULL];
            for (NSString *title in @[@"History one", @"History two", @"History three"]) {
                delegate->stage = 0;
                NSString *path = [[title lowercaseString] stringByReplacingOccurrencesOfString:@" " withString:@"-"];
                NSURL *url;
                if (base) {
                    url = [NSURL URLWithString:[NSString stringWithFormat:@"%@/%@", base, path]];
                } else {
                    NSString *file = [directory stringByAppendingPathComponent:[path stringByAppendingPathExtension:@"html"]];
                    NSString *content = [NSString stringWithFormat:@"<title>%@</title>", title];
                    if (![content writeToFile:file atomically:YES encoding:NSUTF8StringEncoding error:NULL]) {
                        historyPassed = NO;
                        break;
                    }
                    url = [NSURL fileURLWithPath:file];
                }
                addressField.stringValue = [NSString stringWithFormat:@"  %@\n", url.absoluteString];
                [view takeStringURLFrom:addressField];
                deadline = [NSDate dateWithTimeIntervalSinceNow:5];
                while ((delegate->stage != 3 || ![history.currentItem.title isEqualToString:title])
                    && [deadline timeIntervalSinceNow] > 0)
                    [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
                historyPassed &= delegate->stage == 3 && [history.currentItem.URLString isEqualToString:url.absoluteString]
                    && [history.currentItem.originalURLString isEqualToString:url.absoluteString]
                    && [history.currentItem.title isEqualToString:title];
                if ([title isEqualToString:@"History one"])
                    first = [history.currentItem retain];
            }

            NSArray *recent = [history backListWithLimit:1];
            historyPassed &= [history itemAtIndex:-2] == first && [history containsItem:first]
                && history.backListCount >= 2 && recent.count == 1 && recent.lastObject == history.backItem;
            delegate->stage = 0;
            BOOL canJump = [view goToBackForwardItem:first];
            deadline = [NSDate dateWithTimeIntervalSinceNow:5];
            while (canJump && delegate->stage != 3 && [deadline timeIntervalSinceNow] > 0)
                [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
            historyPassed &= canJump && delegate->stage == 3 && history.currentItem == first
                && history.forwardListCount == 2 && first.lastVisitedTimeInterval > 0
                && [history forwardListWithLimit:1].lastObject == history.forwardItem;
            [first release];
            if (!base)
                [files removeItemAtPath:directory error:NULL];
        }
        BOOL encodingPassed = YES;
        if (argc > 1) {
            NSString *base = [NSString stringWithUTF8String:argv[1]];
            NSURL *url = [NSURL URLWithString:[base stringByAppendingString:@"/encoding-fixture"]];
            delegate->stage = 0;
            [frame loadRequest:[NSURLRequest requestWithURL:url]];
            encodingPassed &= view.customTextEncodingName == nil && waitForTitle(view, delegate, @"cafÃ©");
            delegate->stage = 0;
            view.customTextEncodingName = @"UTF-8";
            encodingPassed &= [view.customTextEncodingName isEqualToString:@"UTF-8"]
                && waitForTitle(view, delegate, @"café");
            delegate->stage = 0;
            view.customTextEncodingName = nil;
            encodingPassed &= view.customTextEncodingName == nil && waitForTitle(view, delegate, @"cafÃ©");
            encodingPassed &= [view.mainFrameURL isEqualToString:url.absoluteString] && !delegate->failed;
        }
        BOOL progressPassed = delegate->progressStarted && delegate->progressChanged
            && delegate->progressFinished && delegate->receivedTitle;
        [notifications removeObserver:delegate];
        [view close];
        BOOL closed = frame.webView == nil;
        [frame release];
        [delegate release];
        [view release];
        [window release];
        if (!framePassed || !loaded || !inlineReloaded || !replacement || !historyPassed || !encodingPassed || !progressPassed || !closed) {
            fprintf(stderr, "Legacy WebKit smoke failed (frame=%d, loaded=%d, inlineReload=%d, replacement=%d, history=%d, encoding=%d, progress=%d, closed=%d)\n",
                framePassed, loaded, inlineReloaded, replacement, historyPassed, encodingPassed, progressPassed, closed);
            return 1;
        }
        return 0;
    }
}
