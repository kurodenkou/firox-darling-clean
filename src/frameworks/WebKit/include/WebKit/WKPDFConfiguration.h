#ifndef DARLING_WKPDFCONFIGURATION_H
#define DARLING_WKPDFCONFIGURATION_H

#import <Foundation/Foundation.h>
#import <CoreGraphics/CGGeometry.h>

@interface WKPDFConfiguration : NSObject <NSCopying> {
@private
    CGRect _rect;
    BOOL _allowTransparentBackground;
}

@property CGRect rect;
@property BOOL allowTransparentBackground;

@end

#endif
