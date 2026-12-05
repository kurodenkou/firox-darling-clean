#import <AppKit/AppKit.h>
#import <WebKit/WKNavigationAction.h>
#import <WebKit/WKBackForwardList.h>
#import <WebKit/WKBackForwardListItem.h>
#import <WebKit/WKNavigationDelegate.h>
#import <WebKit/WKNavigationResponse.h>
#import <WebKit/WKSnapshotConfiguration.h>
#import <WebKit/WKWebView.h>
#import <WebKit/WKUIDelegate.h>
#import <WebKit/WKUserContentController.h>
#import <WebKit/WKUserScript.h>
#import <WebKit/WKContentWorld.h>
#import <WebKit/WKFindConfiguration.h>
#import <WebKit/WKFindResult.h>
#import <WebKit/WKError.h>
#import <WebKit/WKFrameInfo.h>
#import <WebKit/WKScriptMessage.h>
#import <WebKit/WKWebViewConfiguration.h>
#import <WebKit/WKPreferences.h>
#import <WebKit/WKWebpagePreferences.h>

#include <stdio.h>

@interface SmokeNavigationDelegate : NSObject <WKNavigationDelegate, WKScriptMessageHandler, WKScriptMessageHandlerWithReply, WKUIDelegate> {
@public
    WKNavigation *expectedNavigation;
    unsigned stage;
    BOOL failed;
    WKWebView *expectedMessageView;
    BOOL receivedMessage;
    BOOL sawAlert;
    BOOL observedLoading;
    BOOL observedFinishedLoading;
    BOOL observedProgress;
    BOOL observedTitle;
    BOOL observedURL;
    BOOL observedBack;
    BOOL observedForward;
    BOOL receivedIsolatedMessage;
    BOOL cancelledByPolicy;
    unsigned responseDecisions;
    BOOL responseMetadataPassed;
    BOOL resetAgentPassed;
    BOOL postMetadataPassed;
    BOOL requestHeaderPassed;
}
@end

@implementation SmokeNavigationDelegate

- (void)webView:(WKWebView *)view runJavaScriptAlertPanelWithMessage:(NSString *)message
    initiatedByFrame:(WKFrameInfo *)frame completionHandler:(void (^)(void))completionHandler
{
    sawAlert = [message isEqualToString:@"Smoke alert"];
    completionHandler();
}

- (void)webView:(WKWebView *)view runJavaScriptConfirmPanelWithMessage:(NSString *)message
    initiatedByFrame:(WKFrameInfo *)frame completionHandler:(void (^)(BOOL))completionHandler
{
    completionHandler([message isEqualToString:@"Smoke confirm"]);
}

- (void)webView:(WKWebView *)view runJavaScriptTextInputPanelWithPrompt:(NSString *)prompt
    defaultText:(NSString *)text initiatedByFrame:(WKFrameInfo *)frame
    completionHandler:(void (^)(NSString *))completionHandler
{
    completionHandler([prompt isEqualToString:@"Smoke prompt"] && [text isEqualToString:@"default"] ? @"café" : nil);
}

- (void)observeValueForKeyPath:(NSString *)key ofObject:(id)object change:(NSDictionary *)change context:(void *)context
{
    id value = [change objectForKey:NSKeyValueChangeNewKey];
    if ([key isEqualToString:@"loading"]) {
        if ([value boolValue])
            observedLoading = YES;
        if (observedLoading && ![value boolValue])
            observedFinishedLoading = YES;
    } else if ([key isEqualToString:@"estimatedProgress"]) {
        observedProgress |= [value doubleValue] > 0;
    } else if ([key isEqualToString:@"title"]) {
        observedTitle |= [value isEqual:@"Darling WebKit smoke test"];
    } else if ([key isEqualToString:@"URL"]) {
        observedURL |= [value isKindOfClass:[NSURL class]];
    } else if ([key isEqualToString:@"canGoBack"]) {
        observedBack |= [value boolValue];
    } else if ([key isEqualToString:@"canGoForward"]) {
        observedForward |= [value boolValue];
    }
}

- (void)userContentController:(WKUserContentController *)controller didReceiveScriptMessage:(WKScriptMessage *)message
{
    if ([message.name isEqualToString:@"darlingIsolatedSmoke"]) {
        receivedIsolatedMessage = message.webView == expectedMessageView && [message.body isEqual:@42]
            && message.world == [WKContentWorld worldWithName:@"Smoke"];
        return;
    }
    receivedMessage = message.webView == expectedMessageView && [message.name isEqualToString:@"darlingSmoke"]
        && message.world == [WKContentWorld pageWorld]
        && [message.body isEqual:@{@"values": @[@42, @YES, @"café"]}];
}

- (void)userContentController:(WKUserContentController *)controller didReceiveScriptMessage:(WKScriptMessage *)message
    replyHandler:(void (^)(id, NSString *))replyHandler
{
    dispatch_async(dispatch_get_main_queue(), ^{
        if ([message.body isEqual:@"reject"]) {
            replyHandler(nil, @"deliberate rejection");
        } else {
            replyHandler(@{@"reply": message.body}, nil);
            replyHandler(nil, @"second reply must be ignored");
        }
    });
}

- (void)webView:(WKWebView *)view decidePolicyForNavigationAction:(WKNavigationAction *)action
    decisionHandler:(void (^)(WKNavigationActionPolicy))decisionHandler
{
    if ([action.request.URL.path isEqualToString:@"/policy-response-allow"])
        requestHeaderPassed = [[action.request valueForHTTPHeaderField:@"X-Darling-Request"]
            isEqualToString:@"guest-navigation"];
    BOOL post = [action.request.URL.path isEqualToString:@"/policy-post"];
    if (post)
        postMetadataPassed = [action.request.HTTPMethod isEqualToString:@"POST"]
            && [[action.request valueForHTTPHeaderField:@"Content-Type"]
                hasPrefix:@"application/x-www-form-urlencoded"];
    BOOL cancel = post || [action.request.URL.path isEqualToString:@"/policy-cancel"];
    if (cancel)
        cancelledByPolicy = YES;
    decisionHandler(cancel ? WKNavigationActionPolicyCancel : WKNavigationActionPolicyAllow);
}


- (void)webView:(WKWebView *)view decidePolicyForNavigationResponse:(WKNavigationResponse *)navigationResponse
    decisionHandler:(void (^)(WKNavigationResponsePolicy))decisionHandler
{
    NSURLResponse *response = navigationResponse.response;
    NSString *path = response.URL.path;
    BOOL cancel = [path isEqualToString:@"/policy-response-cancel"];
    if ([path isEqualToString:@"/history-middle"]) {
        for (NSString *name in [(NSHTTPURLResponse *)response allHeaderFields]) {
            if ([[name lowercaseString] isEqualToString:@"x-darling-agent"])
                resetAgentPassed = [[[(NSHTTPURLResponse *)response allHeaderFields] objectForKey:name]
                    hasSuffix:@"DarlingSmoke/1.0"];
        }
    }
    if (cancel || [path isEqualToString:@"/policy-response-allow"]) {
        ++responseDecisions;
        NSDictionary *headers = [(NSHTTPURLResponse *)response allHeaderFields];
        NSMutableDictionary *normalized = [NSMutableDictionary dictionary];
        for (NSString *name in headers)
            [normalized setObject:[headers objectForKey:name] forKey:[name lowercaseString]];
        if (!cancel) {
            responseMetadataPassed &= [[normalized objectForKey:@"x-darling-request-seen"] isEqualToString:@"yes"];
            responseMetadataPassed &= [[normalized objectForKey:@"x-darling-agent"] isEqualToString:@"DarlingCustom/2.0"];
        }
        NSString *repeated = [normalized objectForKey:@"x-darling-repeated"];
        responseMetadataPassed &= [[normalized objectForKey:@"x-darling-fixture"] isEqualToString:@"present"]
            && [repeated containsString:@"first"] && [repeated containsString:@"second"];
        responseMetadataPassed &= navigationResponse.isForMainFrame && navigationResponse.canShowMIMEType
            && [response isKindOfClass:[NSHTTPURLResponse class]]
            && [(NSHTTPURLResponse *)response statusCode] == 203
            && [response.MIMEType isEqualToString:@"text/html"] && response.expectedContentLength > 0;
    }
    decisionHandler(cancel ? WKNavigationResponsePolicyCancel : WKNavigationResponsePolicyAllow);
}

- (void)webView:(WKWebView *)view didStartProvisionalNavigation:(WKNavigation *)navigation
{
    failed |= navigation != expectedNavigation || stage != 0;
    stage = 1;
}

- (void)webView:(WKWebView *)view didCommitNavigation:(WKNavigation *)navigation
{
    failed |= navigation != expectedNavigation || stage != 1;
    stage = 2;
}

- (void)webView:(WKWebView *)view didFinishNavigation:(WKNavigation *)navigation
{
    failed |= navigation != expectedNavigation || stage != 2;
    stage = 3;
}

- (void)webView:(WKWebView *)view didFailProvisionalNavigation:(WKNavigation *)navigation withError:(NSError *)error
{
    failed |= navigation != expectedNavigation || (stage != 1 && !cancelledByPolicy) || !error;
    if (cancelledByPolicy) {
        NSURL *failedURL = error.userInfo[NSURLErrorFailingURLErrorKey];
        failed |= ![error.domain isEqualToString:NSURLErrorDomain] || error.code != NSURLErrorCancelled
            || ![failedURL.path isEqualToString:@"/policy-cancel"];
    }
    stage = 4;
}

@end

int main(int argc, char **argv)
{
    @autoreleasepool {
        [NSApplication sharedApplication];
        NSRect frame = NSMakeRect(0, 0, 320, 240);
        WKWebViewConfiguration *configuration = [[WKWebViewConfiguration alloc] init];
        configuration.applicationNameForUserAgent = @"DarlingSmoke/1.0";
        BOOL fontSizePassed = configuration.preferences.minimumFontSize == 0;
        configuration.preferences.minimumFontSize = 12.25;
        WKUserContentController *controller = configuration.userContentController;
        WKUserScript *atStart = [[WKUserScript alloc] initWithSource:@"window.darlingStart = 'start';"
            injectionTime:WKUserScriptInjectionTimeAtDocumentStart forMainFrameOnly:YES];
        WKUserScript *atEnd = [[WKUserScript alloc] initWithSource:@"window.darlingEnd = !!document.body;"
            injectionTime:WKUserScriptInjectionTimeAtDocumentEnd forMainFrameOnly:NO];
        [controller addUserScript:atStart];
        [controller addUserScript:atEnd];
        [atStart release];
        [atEnd release];
        WKWebView *view = [[WKWebView alloc] initWithFrame:frame configuration:configuration];
        NSWindow *window = [[NSWindow alloc] initWithContentRect:frame
            styleMask:NSTitledWindowMask backing:NSBackingStoreBuffered defer:NO];
        window.contentView = view;
        [window orderFront:nil];

        SmokeNavigationDelegate *delegate = [[SmokeNavigationDelegate alloc] init];
        view.navigationDelegate = delegate;
        view.UIDelegate = delegate;
        delegate->expectedMessageView = view;
        NSArray *observedKeys = @[@"loading", @"estimatedProgress", @"title", @"URL", @"canGoBack", @"canGoForward"];
        for (NSString *key in observedKeys)
            [view addObserver:delegate forKeyPath:key options:NSKeyValueObservingOptionNew context:NULL];
        [controller addScriptMessageHandler:delegate name:@"darlingSmoke"];
        [controller addScriptMessageHandlerWithReply:delegate contentWorld:[WKContentWorld pageWorld] name:@"darlingReply"];
        delegate->expectedNavigation = [view loadHTMLString:@"<title>Darling WebKit smoke test</title><body style='min-height:2000px'><script>document.body.dataset.atStart=window.darlingStart;</script><iframe hidden srcdoc='<p>Frame</p>'></iframe><p>Ready</p><button onmousemove='this.dataset.hovered=1' style='position:absolute;top:40px;left:30px;width:120px;height:40px' onclick='this.textContent=\"Clicked\"'>Click</button><input style='position:absolute;top:90px;left:30px;width:120px'><script>window.releases=[];document.addEventListener('keyup',e=>releases.push(e.key));</script>" baseURL:nil];
        if (!delegate->expectedNavigation) {
            fputs("Could not start a WebKit navigation\n", stderr);
            return 1;
        }

        NSDate *deadline = [NSDate dateWithTimeIntervalSinceNow:20];
        while (delegate->stage != 3 || ![view.title isEqualToString:@"Darling WebKit smoke test"]) {
            if ([deadline timeIntervalSinceNow] <= 0) {
                fprintf(stderr, "Timed out waiting for the page title (stage=%u, loading=%d, title=%s)\n",
                    delegate->stage, view.isLoading, view.title.UTF8String ?: "(nil)");
                return 1;
            }
            [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
        }

        __block BOOL completed = NO;
        __block BOOL passed = NO;
        [view evaluateJavaScript:@"document.querySelector('p').textContent === 'Ready' && "
            "navigator.userAgent.endsWith('DarlingSmoke/1.0') && document.body.dataset.atStart === 'start' && window.darlingEnd === true && "
            "document.querySelector('iframe').contentWindow.darlingEnd === true && "
            "typeof document.querySelector('iframe').contentWindow.darlingStart === 'undefined'" completionHandler:^(id result, NSError *error) {
            passed = error == nil && [result boolValue];
            completed = YES;
        }];
        while (!completed && [deadline timeIntervalSinceNow] > 0)
            [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];

        NSPoint point = [view convertPoint:NSMakePoint(60, 180) toView:nil];
        NSTimeInterval timestamp = [NSProcessInfo processInfo].systemUptime;
        NSEvent *down = [NSEvent mouseEventWithType:NSLeftMouseDown location:point modifierFlags:0
            timestamp:timestamp windowNumber:window.windowNumber context:nil eventNumber:1 clickCount:1 pressure:1];
        NSEvent *up = [NSEvent mouseEventWithType:NSLeftMouseUp location:point modifierFlags:0
            timestamp:timestamp windowNumber:window.windowNumber context:nil eventNumber:2 clickCount:1 pressure:0];
        NSEvent *move = [NSEvent mouseEventWithType:NSMouseMoved location:point
            modifierFlags:0 window:window clickCount:0 deltaX:0 deltaY:0];
        [window sendEvent:move];
        [window sendEvent:down];
        [window sendEvent:up];
        NSPoint fieldPoint = [view convertPoint:NSMakePoint(60, 135) toView:nil];
        [window sendEvent:[NSEvent mouseEventWithType:NSLeftMouseDown location:fieldPoint modifierFlags:0
            timestamp:timestamp windowNumber:window.windowNumber context:nil eventNumber:3 clickCount:1 pressure:1]];
        [window sendEvent:[NSEvent mouseEventWithType:NSLeftMouseUp location:fieldPoint modifierFlags:0
            timestamp:timestamp windowNumber:window.windowNumber context:nil eventNumber:4 clickCount:1 pressure:0]];
        __block BOOL focused = NO;
        __block BOOL focusChecked = NO;
        deadline = [NSDate dateWithTimeIntervalSinceNow:5];
        while (!focused && [deadline timeIntervalSinceNow] > 0) {
            focusChecked = NO;
            [view evaluateJavaScript:@"document.activeElement.tagName === 'INPUT'" completionHandler:^(id result, NSError *error) {
                focused = error == nil && [result boolValue];
                focusChecked = YES;
            }];
            while (!focusChecked && [deadline timeIntervalSinceNow] > 0)
                [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
        }
        if (!focused) {
            fputs("AppKit click did not focus the HTML input field\n", stderr);
            return 1;
        }

        for (NSString *character in @[@"a", @"b", @"\x7f", @"é"]) {
            for (NSNumber *type in @[@(NSKeyDown), @(NSKeyUp)]) {
                NSEvent *key = [NSEvent keyEventWithType:type.unsignedIntegerValue location:fieldPoint
                    modifierFlags:0 timestamp:timestamp windowNumber:window.windowNumber context:nil
                    characters:character charactersIgnoringModifiers:character isARepeat:NO keyCode:0];
                [window sendEvent:key];
            }
        }

        NSEvent *scroll = [NSEvent mouseEventWithType:NSScrollWheel location:point
            modifierFlags:0 window:window clickCount:0 deltaX:0 deltaY:-3];
        [window sendEvent:scroll];

        __block BOOL clicked = NO;
        __block BOOL clickChecked = NO;
        deadline = [NSDate dateWithTimeIntervalSinceNow:5];
        while (!clicked && [deadline timeIntervalSinceNow] > 0) {
            clickChecked = NO;
            [view evaluateJavaScript:@"document.querySelector('button').textContent === 'Clicked' && "
                "document.querySelector('button').dataset.hovered === '1' && scrollY > 0 && document.querySelector('input').value === 'aé' && releases.includes('é')" completionHandler:^(id result, NSError *error) {
                clicked = error == nil && [result boolValue];
                clickChecked = YES;
            }];
            while (!clickChecked && [deadline timeIntervalSinceNow] > 0)
                [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
        }
        if (!clicked)
            fputs("AppKit pointer or keyboard input did not reach the page\n", stderr);

        delegate->stage = 0;
        NSURL *cancelledURL = [NSURL URLWithString:@"http://127.0.0.1:1/policy-cancel"];
        delegate->expectedNavigation = [view loadRequest:[NSURLRequest requestWithURL:cancelledURL]];
        deadline = [NSDate dateWithTimeIntervalSinceNow:5];
        while (delegate->expectedNavigation && delegate->stage != 4 && [deadline timeIntervalSinceNow] > 0)
            [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
        BOOL policyPassed = delegate->stage == 4 && delegate->cancelledByPolicy
            && [view.title isEqualToString:@"Darling WebKit smoke test"];
        if (!policyPassed)
            fputs("Navigation policy did not cancel the requested load\n", stderr);
        delegate->cancelledByPolicy = NO;

        NSString *missingDirectory = [NSTemporaryDirectory()
            stringByAppendingPathComponent:[[NSUUID UUID] UUIDString]];
        NSURL *missingFile = [NSURL fileURLWithPath:[missingDirectory stringByAppendingPathComponent:@"page.html"]];
        delegate->stage = 0;
        delegate->expectedNavigation = [view loadRequest:[NSURLRequest requestWithURL:missingFile]];
        deadline = [NSDate dateWithTimeIntervalSinceNow:10];
        while (delegate->expectedNavigation && delegate->stage != 4 && [deadline timeIntervalSinceNow] > 0)
            [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
        BOOL navigationPassed = !delegate->failed && delegate->stage == 4;
        if (!navigationPassed)
            fputs("Navigation delegate callbacks failed\n", stderr);

        delegate->stage = 0;
        [view evaluateJavaScript:@"window.webkit.messageHandlers.darlingSmoke.postMessage({values: [42, true, 'café']})"
            completionHandler:nil];
        deadline = [NSDate dateWithTimeIntervalSinceNow:5];
        while (!delegate->receivedMessage && [deadline timeIntervalSinceNow] > 0)
            [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
        BOOL messagePassed = delegate->receivedMessage;
        if (!messagePassed)
            fputs("Page script message did not reach its Cocoa handler\n", stderr);
        [view evaluateJavaScript:@"window.webkit.messageHandlers.darlingReply.postMessage(42)"
            ".then(value => window.replyValue = value.reply);"
            "window.webkit.messageHandlers.darlingReply.postMessage('reject')"
            ".catch(error => window.replyError = String(error)); void 0;" completionHandler:nil];
        __block BOOL replyPassed = NO;
        __block BOOL replyChecked = NO;
        deadline = [NSDate dateWithTimeIntervalSinceNow:5];
        while (!replyPassed && [deadline timeIntervalSinceNow] > 0) {
            replyChecked = NO;
            [view evaluateJavaScript:@"window.replyValue === 42 && (window.replyError || '').includes('deliberate rejection')"
                completionHandler:^(id value, NSError *error) {
                    replyPassed = !error && [value boolValue];
                    replyChecked = YES;
                }];
            while (!replyChecked && [deadline timeIntervalSinceNow] > 0)
                [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
        }
        if (!replyPassed)
            fputs("Script message promises did not receive their replies\n", stderr);
        [controller removeScriptMessageHandlerForName:@"darlingReply"];
        [controller removeScriptMessageHandlerForName:@"darlingSmoke"];
        __block BOOL dialogChecked = NO;
        __block BOOL dialogPassed = NO;
        [view evaluateJavaScript:@"alert('Smoke alert'); confirm('Smoke confirm') && prompt('Smoke prompt', 'default') === 'café'"
            completionHandler:^(id value, NSError *error) {
                dialogPassed = !error && [value boolValue];
                dialogChecked = YES;
            }];
        deadline = [NSDate dateWithTimeIntervalSinceNow:5];
        while (!dialogChecked && [deadline timeIntervalSinceNow] > 0)
            [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
        dialogPassed &= delegate->sawAlert;
        view.UIDelegate = nil;
        dialogChecked = NO;
        [view evaluateJavaScript:@"alert('Dismissed'); !confirm('Cancelled') && prompt('Cancelled') === null"
            completionHandler:^(id value, NSError *error) {
                dialogPassed &= !error && [value boolValue];
                dialogChecked = YES;
            }];
        deadline = [NSDate dateWithTimeIntervalSinceNow:5];
        while (!dialogChecked && [deadline timeIntervalSinceNow] > 0)
            [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
        dialogPassed &= dialogChecked;
        if (!dialogPassed)
            fputs("JavaScript dialogs did not reach the UI delegate or return the expected values\n", stderr);

        [controller removeAllUserScripts];
        WKUserScript *replacementScript = [[WKUserScript alloc] initWithSource:@"window.darlingReplacement = true;"
            injectionTime:WKUserScriptInjectionTimeAtDocumentStart forMainFrameOnly:YES];
        [controller addUserScript:replacementScript];
        [replacementScript release];
        WKContentWorld *isolated = [WKContentWorld worldWithName:@"Smoke"];
        [controller addScriptMessageHandler:delegate contentWorld:isolated name:@"darlingIsolatedSmoke"];
        WKUserScript *isolatedScript = [[WKUserScript alloc]
            initWithSource:@"window.darlingIsolated = 42; document.body.setAttribute('data-isolated', 'visible');"
            injectionTime:WKUserScriptInjectionTimeAtDocumentEnd forMainFrameOnly:YES inContentWorld:isolated];
        [controller addUserScript:isolatedScript];
        [isolatedScript release];
        NSData *document = [@"<title>Encoded café</title><body style='background:#ff0000'><a href='next.html'>Next</a>"
            dataUsingEncoding:NSUTF16LittleEndianStringEncoding];
        NSURL *baseURL = [NSURL URLWithString:@"https://example.invalid/docs/index.html"];
        delegate->expectedNavigation = [view loadData:document MIMEType:@"text/html"
            characterEncodingName:@"UTF-16LE" baseURL:baseURL];
        deadline = [NSDate dateWithTimeIntervalSinceNow:5];
        while (delegate->expectedNavigation
            && (delegate->stage != 3 || ![view.title isEqualToString:@"Encoded café"])
            && [deadline timeIntervalSinceNow] > 0)
            [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
        __block BOOL dataChecked = NO;
        __block BOOL dataPassed = NO;
        if (delegate->stage == 3 && !delegate->failed && [view.title isEqualToString:@"Encoded café"]) {
            [view evaluateJavaScript:@"document.querySelector('a').href === 'https://example.invalid/docs/next.html' && "
                "window.darlingReplacement === true && typeof window.darlingStart === 'undefined' && "
                "typeof window.darlingEnd === 'undefined' && typeof window.darlingIsolated === 'undefined' && "
                "document.body.dataset.isolated === 'visible' && "
                "(!window.webkit || !window.webkit.messageHandlers || !window.webkit.messageHandlers.darlingIsolatedSmoke) && "
                "(!window.webkit || !window.webkit.messageHandlers || !window.webkit.messageHandlers.darlingSmoke)" completionHandler:^(id result, NSError *error) {
                dataPassed = !error && [result boolValue];
                dataChecked = YES;
            }];
            while (!dataChecked && [deadline timeIntervalSinceNow] > 0)
                [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
        }
        __block unsigned worldChecks = 0;
        __block BOOL worldsPassed = YES;
        [view evaluateJavaScript:@"window.webkit.messageHandlers.darlingIsolatedSmoke.postMessage(window.darlingIsolated); window.darlingIsolated" inFrame:nil
            inContentWorld:[WKContentWorld worldWithName:@"Smoke"] completionHandler:^(id value, NSError *error) {
                worldsPassed &= !error && [value isEqual:@42];
                ++worldChecks;
            }];
        [view evaluateJavaScript:@"typeof window.darlingIsolated === 'undefined'"
            inFrame:nil inContentWorld:[WKContentWorld defaultClientWorld] completionHandler:^(id value, NSError *error) {
                worldsPassed &= !error && [value boolValue];
                ++worldChecks;
            }];
        deadline = [NSDate dateWithTimeIntervalSinceNow:5];
        while ((worldChecks < 2 || !delegate->receivedIsolatedMessage) && [deadline timeIntervalSinceNow] > 0)
            [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
        worldsPassed &= worldChecks == 2 && delegate->receivedIsolatedMessage;
        [controller removeAllScriptMessageHandlersFromContentWorld:isolated];
        if (!worldsPassed)
            fputs("Content worlds did not isolate JavaScript globals\n", stderr);

        __block unsigned asyncChecks = 0;
        __block BOOL asyncPassed = YES;
        [view callAsyncJavaScript:@"await Promise.resolve(); return [label, input.when.getTime(), input.items, window.darlingIsolated];"
            arguments:@{@"label": @"café", @"input": @{@"when": [NSDate dateWithTimeIntervalSince1970:123],
                @"items": @[@YES, [NSNull null]]}}
            inFrame:nil inContentWorld:isolated completionHandler:^(id value, NSError *error) {
                asyncPassed &= !error && [value isEqual:@[@"café", @123000, @[@YES, [NSNull null]], @42]];
                ++asyncChecks;
            }];
        [view callAsyncJavaScript:@"return Promise.reject(new Error('async smoke rejection'));"
            arguments:nil inFrame:nil inContentWorld:isolated completionHandler:^(id value, NSError *error) {
                asyncPassed &= !value && [error.domain isEqualToString:WKErrorDomain]
                    && error.code == WKErrorJavaScriptExceptionOccurred;
                ++asyncChecks;
            }];
        [view evaluateJavaScript:@"(() => 42)" completionHandler:^(id value, NSError *error) {
                asyncPassed &= !value && [error.domain isEqualToString:WKErrorDomain]
                    && error.code == WKErrorJavaScriptResultTypeIsUnsupported;
                ++asyncChecks;
            }];
        WKFrameInfo *invalidFrame = [[[WKFrameInfo alloc] init] autorelease];
        [view callAsyncJavaScript:@"return 42;" arguments:nil inFrame:invalidFrame
            inContentWorld:isolated completionHandler:^(id value, NSError *error) {
                asyncPassed &= !value && [error.domain isEqualToString:WKErrorDomain]
                    && error.code == WKErrorJavaScriptInvalidFrameTarget;
                ++asyncChecks;
            }];
        [view callAsyncJavaScript:@"return input;" arguments:@{@"input": [NSData data]}
            inFrame:nil inContentWorld:isolated completionHandler:^(id value, NSError *error) {
                asyncPassed &= !value && [error.domain isEqualToString:WKErrorDomain]
                    && error.code == WKErrorJavaScriptExceptionOccurred
                    && [error.localizedDescription isEqualToString:@"Invalid JavaScript arguments"];
                ++asyncChecks;
            }];
        deadline = [NSDate dateWithTimeIntervalSinceNow:5];
        while (asyncChecks < 5 && [deadline timeIntervalSinceNow] > 0)
            [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
        asyncPassed &= asyncChecks == 5;
        if (!asyncPassed)
            fputs("Asynchronous JavaScript arguments or promise completion failed\n", stderr);

        if (!dataPassed)
            fputs("Byte-backed navigation did not preserve encoding, base URL, or updated user scripts\n", stderr);

        WKFindConfiguration *find = [[WKFindConfiguration alloc] init];
        find.backwards = YES;
        __block unsigned findChecks = 0;
        __block BOOL findPassed = YES;
        [view findString:@"nExT" withConfiguration:find completionHandler:^(WKFindResult *result) {
            findPassed &= result.matchFound;
            ++findChecks;
        }];
        find.caseSensitive = YES;
        find.wraps = NO;
        [view findString:@"nExT" withConfiguration:find completionHandler:^(WKFindResult *result) {
            findPassed &= !result.matchFound;
            ++findChecks;
        }];
        [view findString:@"" withConfiguration:nil completionHandler:^(WKFindResult *result) {
            findPassed &= !result.matchFound;
            ++findChecks;
        }];
        [find release];
        deadline = [NSDate dateWithTimeIntervalSinceNow:5];
        while (findChecks < 3 && [deadline timeIntervalSinceNow] > 0)
            [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
        findPassed &= findChecks == 3;
        if (!findPassed)
            fputs("Find in page did not report the expected matches\n", stderr);

        NSString *measureTinyText = @"(() => { const span = document.createElement('span');"
            "span.style = 'position:absolute;font:4px monospace;white-space:nowrap';"
            "span.textContent = 'MMMMMMMMMMMM'; document.body.appendChild(span);"
            "const width = span.getBoundingClientRect().width; span.remove(); return width; })()";
        for (NSNumber *size in @[@12.25, @0, @20, @0]) {
            configuration.preferences.minimumFontSize = size.doubleValue;
            __block BOOL measured = NO;
            __block BOOL expectedSize = NO;
            [view evaluateJavaScript:measureTinyText completionHandler:^(id value, NSError *error) {
                double width = [value doubleValue];
                expectedSize = !error && (size.doubleValue ? width > 80 : width > 0 && width < 40);
                measured = YES;
            }];
            deadline = [NSDate dateWithTimeIntervalSinceNow:5];
            while (!measured && [deadline timeIntervalSinceNow] > 0)
                [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
            fontSizePassed &= measured && expectedSize;
        }
        if (!fontSizePassed)
            fputs("Minimum font size did not update text layout\n", stderr);

        BOOL zoomPassed = view.pageZoom == 1.0;
        for (NSNumber *factor in @[@2.0, @1.0]) {
            view.pageZoom = factor.doubleValue;
            __block BOOL zoomChecked = NO;
            __block BOOL expectedLayout = NO;
            NSInteger width = (NSInteger)(view.bounds.size.width / factor.doubleValue);
            deadline = [NSDate dateWithTimeIntervalSinceNow:5];
            while (!expectedLayout && [deadline timeIntervalSinceNow] > 0) {
                zoomChecked = NO;
                [view evaluateJavaScript:@"innerWidth" completionHandler:^(id value, NSError *error) {
                    expectedLayout = !error && [value integerValue] == width;
                    zoomChecked = YES;
                }];
                while (!zoomChecked && [deadline timeIntervalSinceNow] > 0)
                    [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
            }
            zoomPassed &= expectedLayout && view.pageZoom == factor.doubleValue;
        }
        if (!zoomPassed)
            fputs("Page zoom did not update content layout\n", stderr);

        WKSnapshotConfiguration *crop = [[WKSnapshotConfiguration alloc] init];
        crop.rect = CGRectMake(20, 20, 80, 40);
        crop.snapshotWidth = @160;
        crop.afterScreenUpdates = NO;
        WKSnapshotConfiguration *invalid = [crop copy];
        invalid.rect = CGRectMake(-10, 10, 80, 40);
        __block unsigned snapshotChecks = 0;
        __block BOOL snapshotPassed = YES;
        [view takeSnapshotWithConfiguration:nil completionHandler:^(NSImage *image, NSError *error) {
            snapshotPassed &= !error && image.size.width == 320 && image.size.height == 240;
            ++snapshotChecks;
        }];
        [view takeSnapshotWithConfiguration:crop completionHandler:^(NSImage *image, NSError *error) {
            NSBitmapImageRep *bitmap = [[image representations] firstObject];
            BOOL red = NO;
            if ([bitmap isKindOfClass:[NSBitmapImageRep class]] && !bitmap.isPlanar
                && bitmap.bitsPerSample == 8 && bitmap.samplesPerPixel >= 3
                && bitmap.pixelsWide == 160 && bitmap.pixelsHigh == 80 && bitmap.bitmapData) {
                const unsigned char *pixel = bitmap.bitmapData + 40 * bitmap.bytesPerRow
                    + 80 * bitmap.bitsPerPixel / 8;
                red = pixel[0] > 230 && pixel[1] < 25 && pixel[2] < 25;
            }
            snapshotPassed &= !error && image.size.width == 160 && image.size.height == 80 && red;
            ++snapshotChecks;
        }];
        [view takeSnapshotWithConfiguration:invalid completionHandler:^(NSImage *image, NSError *error) {
            snapshotPassed &= !image && error != nil;
            ++snapshotChecks;
        }];
        [invalid release];
        [crop release];
        deadline = [NSDate dateWithTimeIntervalSinceNow:5];
        while (snapshotChecks < 3 && [deadline timeIntervalSinceNow] > 0)
            [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
        snapshotPassed &= snapshotChecks == 3;
        if (!snapshotPassed)
            fputs("Snapshot requests did not return the expected images or error\n", stderr);

        NSString *directory = [NSTemporaryDirectory() stringByAppendingPathComponent:[[NSUUID UUID] UUIDString]];
        NSString *documentPath = [directory stringByAppendingPathComponent:@"local page.html"];
        NSString *stylesheet = [directory stringByAppendingPathComponent:@"local style.css"];
        NSFileManager *files = [NSFileManager defaultManager];
        BOOL fixtures = [files createDirectoryAtPath:directory withIntermediateDirectories:YES attributes:nil error:NULL]
            && [@"<title>Local page</title><link rel='stylesheet' href='local%20style.css'><body>Page</body>"
                writeToFile:documentPath atomically:YES encoding:NSUTF8StringEncoding error:NULL]
            && [@"body { color: rgb(12, 34, 56); }"
                writeToFile:stylesheet atomically:YES encoding:NSUTF8StringEncoding error:NULL];
        __block BOOL localChecked = NO;
        __block BOOL localPassed = NO;
        if (fixtures) {
            NSURL *localURL = [NSURL fileURLWithPath:documentPath];
            delegate->stage = 0;
            delegate->expectedNavigation = [view loadRequest:[NSURLRequest requestWithURL:localURL]];
            deadline = [NSDate dateWithTimeIntervalSinceNow:5];
            while ((delegate->stage != 3 || ![view.title isEqualToString:@"Local page"])
                && [deadline timeIntervalSinceNow] > 0)
                [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
            if (delegate->stage == 3 && [view.URL.path isEqualToString:localURL.path]
                && [view.backForwardList.currentItem.URL.path isEqualToString:localURL.path]) {
                [view evaluateJavaScript:@"getComputedStyle(document.body).color"
                    completionHandler:^(id result, NSError *error) {
                        localPassed = !error && [result isEqual:@"rgb(12, 34, 56)"];
                        localChecked = YES;
                    }];
                while (!localChecked && [deadline timeIntervalSinceNow] > 0)
                    [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
            }
        }
        [files removeItemAtPath:directory error:NULL];
        if (!localPassed)
            fputs("Darling file URL or relative stylesheet did not load\n", stderr);

        BOOL responsePassed = YES;
        if (argc > 1) {
            NSString *base = [NSString stringWithUTF8String:argv[1]];
            delegate->responseMetadataPassed = YES;
            view.customUserAgent = @"DarlingCustom/2.0";
            delegate->stage = 0;
            NSURL *allowed = [NSURL URLWithString:[base stringByAppendingString:@"/policy-response-allow"]];
            NSMutableURLRequest *request = [NSMutableURLRequest requestWithURL:allowed];
            [request setValue:@"guest-navigation" forHTTPHeaderField:@"X-Darling-Request"];
            delegate->expectedNavigation = [view loadRequest:request];
            deadline = [NSDate dateWithTimeIntervalSinceNow:10];
            while ((delegate->stage != 3 || ![view.title isEqualToString:@"Allowed response"])
                && [deadline timeIntervalSinceNow] > 0)
                [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
            responsePassed = delegate->stage == 3 && delegate->requestHeaderPassed
                && [view.title isEqualToString:@"Allowed response"];

            __block BOOL customAgentChecked = NO;
            __block BOOL customAgentPassed = NO;
            [view evaluateJavaScript:@"navigator.userAgent" completionHandler:^(id value, NSError *error) {
                customAgentPassed = !error && [value isEqual:@"DarlingCustom/2.0"];
                customAgentChecked = YES;
            }];
            deadline = [NSDate dateWithTimeIntervalSinceNow:5];
            while (!customAgentChecked && [deadline timeIntervalSinceNow] > 0)
                [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
            responsePassed &= customAgentPassed;

            [view evaluateJavaScript:@"document.forms[0].submit()" completionHandler:nil];
            deadline = [NSDate dateWithTimeIntervalSinceNow:5];
            while (!delegate->postMetadataPassed && [deadline timeIntervalSinceNow] > 0)
                [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
            responsePassed &= delegate->postMetadataPassed;
            delegate->cancelledByPolicy = NO;

            WKBackForwardList *history = view.backForwardList;
            WKBackForwardListItem *allowedItem = [[history currentItem] retain];
            delegate->stage = 0;
            NSURL *denied = [NSURL URLWithString:[base stringByAppendingString:@"/policy-response-cancel"]];
            delegate->expectedNavigation = [view loadRequest:[NSURLRequest requestWithURL:denied]];
            deadline = [NSDate dateWithTimeIntervalSinceNow:10];
            while ((delegate->responseDecisions < 2 || view.isLoading) && [deadline timeIntervalSinceNow] > 0)
                [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
            responsePassed &= delegate->responseDecisions == 2 && delegate->responseMetadataPassed
                && !view.isLoading && [view.title isEqualToString:@"Allowed response"];
            view.customUserAgent = nil;
            BOOL historyPassed = [allowedItem.URL isEqual:allowed] && [allowedItem.initialURL isEqual:allowed];
            for (NSString *path in @[@"/history-middle", @"/history-last"]) {
                NSURL *url = [NSURL URLWithString:[base stringByAppendingString:path]];
                delegate->stage = 0;
                delegate->expectedNavigation = [view loadRequest:[NSURLRequest requestWithURL:url]];
                deadline = [NSDate dateWithTimeIntervalSinceNow:5];
                while (delegate->stage != 3 && [deadline timeIntervalSinceNow] > 0)
                    [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
                historyPassed &= delegate->stage == 3 && [history.currentItem.URL isEqual:url];
            }
            historyPassed &= [history itemAtIndex:-2] == allowedItem && history.forwardItem == nil
                && [history.backItem.URL.path isEqualToString:@"/history-middle"];
            delegate->stage = 0;
            delegate->expectedNavigation = [view goToBackForwardListItem:allowedItem];
            deadline = [NSDate dateWithTimeIntervalSinceNow:5];
            while (delegate->expectedNavigation && delegate->stage != 3 && [deadline timeIntervalSinceNow] > 0)
                [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
            historyPassed &= delegate->stage == 3 && history.currentItem == allowedItem
                && history.forwardList.count == 2 && [history.forwardItem.URL.path isEqualToString:@"/history-middle"]
                && [[[history.forwardList lastObject] URL].path isEqualToString:@"/history-last"];
            [allowedItem release];
            if (!historyPassed)
                fputs("Back-forward history did not preserve entries or navigate to the selected item\n", stderr);

            if (!responsePassed)
                fputs("Navigation response policy did not preserve the expected page or metadata\n", stderr);
            responsePassed &= historyPassed && delegate->resetAgentPassed;

            NSURL *reloadURL = [NSURL URLWithString:[base stringByAppendingString:@"/reload-fixture"]];
            delegate->stage = 0;
            delegate->expectedNavigation = [view loadRequest:[NSURLRequest requestWithURL:reloadURL]];
            deadline = [NSDate dateWithTimeIntervalSinceNow:5];
            while ((delegate->stage != 3 || ![view.title isEqualToString:@"Reload asset 1"])
                && [deadline timeIntervalSinceNow] > 0)
                [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
            WKBackForwardListItem *reloadItem = [history.currentItem retain];
            BOOL reloadPassed = delegate->stage == 3 && [view.title isEqualToString:@"Reload asset 1"];

            delegate->stage = 0;
            delegate->expectedNavigation = [view reloadFromOrigin];
            deadline = [NSDate dateWithTimeIntervalSinceNow:5];
            while ((delegate->stage != 3 || ![view.title isEqualToString:@"Reload asset 2"])
                && [deadline timeIntervalSinceNow] > 0)
                [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
            reloadPassed &= delegate->expectedNavigation && delegate->stage == 3
                && [view.title isEqualToString:@"Reload asset 2"] && history.currentItem == reloadItem;
            [reloadItem release];
            if (!reloadPassed)
                fputs("Reload from origin did not fetch a fresh cacheable resource\n", stderr);
            responsePassed &= reloadPassed;
        }

        WKWebViewConfiguration *restrictedConfiguration = [[WKWebViewConfiguration alloc] init];
        restrictedConfiguration.defaultWebpagePreferences.allowsContentJavaScript = NO;
        WKWebView *restricted = [[WKWebView alloc] initWithFrame:frame configuration:restrictedConfiguration];
        [restrictedConfiguration release];
        [restricted loadHTMLString:@"<title>Restricted page</title><script>window.pageCodeRan = true;</script>" baseURL:nil];
        deadline = [NSDate dateWithTimeIntervalSinceNow:8];
        while (![restricted.title isEqualToString:@"Restricted page"] && [deadline timeIntervalSinceNow] > 0)
            [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
        __block BOOL restrictedChecked = NO;
        __block BOOL restrictedPassed = NO;
        if ([restricted.title isEqualToString:@"Restricted page"]) {
            [restricted evaluateJavaScript:@"typeof window.pageCodeRan === 'undefined' && document.title === 'Restricted page'"
                completionHandler:^(id value, NSError *error) {
                    restrictedPassed = !error && [value boolValue];
                    restrictedChecked = YES;
                }];
            while (!restrictedChecked && [deadline timeIntervalSinceNow] > 0)
                [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
        }
        [restricted release];
        if (!restrictedPassed)
            fputs("Webpage preferences did not block page JavaScript while allowing app evaluation\n", stderr);

        WKWebViewConfiguration *toggleConfiguration = [[WKWebViewConfiguration alloc] init];
        WKWebView *toggleView = [[WKWebView alloc] initWithFrame:frame configuration:toggleConfiguration];
        BOOL scriptTogglePassed = YES;
        for (NSNumber *enabled in @[@YES, @NO, @YES]) {
            toggleConfiguration.preferences.javaScriptEnabled = enabled.boolValue;
            NSString *expectedTitle = enabled.boolValue ? @"Script ran" : @"Script blocked";
            [toggleView loadHTMLString:@"<title>Script blocked</title><script>document.title = 'Script ran';</script>" baseURL:nil];
            deadline = [NSDate dateWithTimeIntervalSinceNow:5];
            while ((toggleView.isLoading || ![toggleView.title isEqualToString:expectedTitle])
                && [deadline timeIntervalSinceNow] > 0)
                [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
            scriptTogglePassed &= !toggleView.isLoading && [toggleView.title isEqualToString:expectedTitle];
        }
        [toggleView release];
        [toggleConfiguration release];
        if (!scriptTogglePassed)
            fputs("Changing the shared JavaScript preference did not update page script execution\n", stderr);

        BOOL observationPassed = delegate->observedLoading && delegate->observedFinishedLoading
            && delegate->observedProgress && delegate->observedTitle && delegate->observedURL
            && (argc <= 1 || (delegate->observedBack && delegate->observedForward));
        for (NSString *key in observedKeys)
            [view removeObserver:delegate forKeyPath:key];
        if (!observationPassed)
            fputs("Page state KVO notifications did not report the expected values\n", stderr);
        [delegate release];
        [view release];
        [configuration release];
        [window release];
        if (!passed)
            fputs("JavaScript evaluation or user script injection failed\n", stderr);
        return passed && clicked && policyPassed && navigationPassed && messagePassed && replyPassed && dialogPassed && dataPassed && worldsPassed && asyncPassed && findPassed && fontSizePassed && zoomPassed && snapshotPassed && localPassed && responsePassed && observationPassed && restrictedPassed && scriptTogglePassed ? 0 : 1;
    }
}
