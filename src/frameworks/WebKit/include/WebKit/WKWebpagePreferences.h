#pragma once

#import <Foundation/Foundation.h>

@interface WKWebpagePreferences : NSObject <NSCopying> {
@private
    BOOL _allowsContentJavaScript;
}

@property (nonatomic) BOOL allowsContentJavaScript;

@end
