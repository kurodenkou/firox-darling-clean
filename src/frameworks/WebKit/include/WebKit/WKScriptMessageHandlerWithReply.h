#pragma once

#import <Foundation/Foundation.h>

@class WKScriptMessage;
@class WKUserContentController;

@protocol WKScriptMessageHandlerWithReply <NSObject>
- (void)userContentController:(WKUserContentController *)userContentController
    didReceiveScriptMessage:(WKScriptMessage *)message replyHandler:(void (^)(id reply, NSString *errorMessage))replyHandler;
@end
