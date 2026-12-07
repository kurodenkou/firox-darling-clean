#import <AppKit/NSImage.h>
#import <CoreGraphics/CGImage.h>
#import <Foundation/Foundation.h>

typedef NS_OPTIONS(NSUInteger, QLThumbnailGenerationRequestRepresentationTypes) {
    QLThumbnailGenerationRequestRepresentationTypeIcon = 1 << 0,
    QLThumbnailGenerationRequestRepresentationTypeLowQualityThumbnail = 1 << 1,
    QLThumbnailGenerationRequestRepresentationTypeThumbnail = 1 << 2,
    QLThumbnailGenerationRequestRepresentationTypeAll = NSUIntegerMax,
};

typedef NS_ENUM(NSInteger, QLThumbnailRepresentationType) {
    QLThumbnailRepresentationTypeIcon,
    QLThumbnailRepresentationTypeLowQualityThumbnail,
    QLThumbnailRepresentationTypeThumbnail,
};

typedef NS_ENUM(NSInteger, QLThumbnailError) {
    QLThumbnailErrorGenerationFailed = 0,
    QLThumbnailErrorRequestInvalid = 4,
    QLThumbnailErrorRequestCancelled = 5,
};

FOUNDATION_EXPORT NSString *const QLThumbnailErrorDomain;

@interface QLThumbnailGenerationRequest : NSObject <NSCopying> {
@private
    NSURL *_fileURL;
    CGSize _size;
    CGFloat _scale;
    QLThumbnailGenerationRequestRepresentationTypes _representationTypes;
    BOOL _iconMode;
    CGFloat _minimumDimension;
}
@property(nonatomic, readonly, copy) NSURL *fileURL;
@property(nonatomic, readonly) CGSize size;
@property(nonatomic, readonly) CGFloat scale;
@property(nonatomic, readonly) QLThumbnailGenerationRequestRepresentationTypes representationTypes;
@property(nonatomic) BOOL iconMode;
@property(nonatomic) CGFloat minimumDimension;
- (instancetype)initWithFileAtURL:(NSURL *)url size:(CGSize)size scale:(CGFloat)scale
              representationTypes:(QLThumbnailGenerationRequestRepresentationTypes)types;
@end

@interface QLThumbnailRepresentation : NSObject {
@private
    CGImageRef _CGImage;
    NSImage *_NSImage;
    QLThumbnailRepresentationType _type;
}
@property(nonatomic, readonly) CGImageRef CGImage;
@property(nonatomic, readonly) NSImage *NSImage;
@property(nonatomic, readonly) QLThumbnailRepresentationType type;
@end

@interface QLThumbnailGenerator : NSObject {
@private
    NSMutableDictionary *_pendingRequests;
}
@property(class, readonly) QLThumbnailGenerator *sharedGenerator;
- (void)generateBestRepresentationForRequest:(QLThumbnailGenerationRequest *)request
                          completionHandler:(void (^)(QLThumbnailRepresentation *, NSError *))handler;
- (void)cancelRequest:(QLThumbnailGenerationRequest *)request;
@end
