#pragma once

#import <Foundation/Foundation.h>

@class WKScriptMessage;
@class WKUserContentController;

@protocol WKScriptMessageHandler <NSObject>
- (void)userContentController:(WKUserContentController *)userContentController
    didReceiveScriptMessage:(WKScriptMessage *)message;
@end
