#import <QuickLookThumbnailing/QuickLookThumbnailing.h>
#import <QuickLook/QuickLook.h>
#include <dispatch/dispatch.h>
#include <math.h>

NSString *const QLThumbnailErrorDomain = @"QLThumbnailErrorDomain";

@implementation QLThumbnailGenerationRequest
@synthesize fileURL = _fileURL, size = _size, scale = _scale;
@synthesize representationTypes = _representationTypes;
@synthesize iconMode = _iconMode, minimumDimension = _minimumDimension;

- (instancetype)initWithFileAtURL:(NSURL *)url size:(CGSize)size scale:(CGFloat)scale
              representationTypes:(QLThumbnailGenerationRequestRepresentationTypes)types {
    self = [super init];
    if (self) {
        _fileURL = [url copy];
        _size = size;
        _scale = scale;
        _representationTypes = types;
    }
    return self;
}

- (id)copyWithZone:(NSZone *)zone {
    QLThumbnailGenerationRequest *result = [[[self class] allocWithZone:zone]
            initWithFileAtURL:_fileURL size:_size scale:_scale representationTypes:_representationTypes];
    result.iconMode = _iconMode;
    result.minimumDimension = _minimumDimension;
    return result;
}

- (void)dealloc {
    [_fileURL release];
    [super dealloc];
}
@end

@interface QLThumbnailRepresentation ()
- (instancetype)initWithImage:(CGImageRef)image scale:(CGFloat)scale
                         type:(QLThumbnailRepresentationType)type;
@end

@implementation QLThumbnailRepresentation
@synthesize CGImage = _CGImage, NSImage = _NSImage, type = _type;

- (instancetype)initWithImage:(CGImageRef)image scale:(CGFloat)scale
                         type:(QLThumbnailRepresentationType)type {
    self = [super init];
    if (self) {
        _CGImage = CGImageRetain(image);
        _type = type;
        _NSImage = [[NSImage alloc] initWithCGImage:image
                size:NSMakeSize(CGImageGetWidth(image) / scale, CGImageGetHeight(image) / scale)];
    }
    return self;
}

- (void)dealloc {
    CGImageRelease(_CGImage);
    [_NSImage release];
    [super dealloc];
}
@end

static NSError *thumbnailError(QLThumbnailError code, QLThumbnailGenerationRequest *request) {
    NSDictionary *info = request.fileURL ? @{NSURLErrorKey:request.fileURL} : nil;
    return [NSError errorWithDomain:QLThumbnailErrorDomain code:code userInfo:info];
}

static QLThumbnailRepresentation *generateThumbnail(QLThumbnailGenerationRequest *request, NSError **error) {
    CGSize size = request.size;
    CGFloat scale = request.scale;
    QLThumbnailGenerationRequestRepresentationTypes options = request.representationTypes;
    if (!request.fileURL.isFileURL || !isfinite(size.width) || !isfinite(size.height) ||
        !isfinite(scale) || size.width <= 0 || size.height <= 0 || scale <= 0 ||
        !(options & (QLThumbnailGenerationRequestRepresentationTypeIcon |
                     QLThumbnailGenerationRequestRepresentationTypeLowQualityThumbnail |
                     QLThumbnailGenerationRequestRepresentationTypeThumbnail)) ||
        ![[NSFileManager defaultManager] fileExistsAtPath:request.fileURL.path]) {
        *error = thumbnailError(QLThumbnailErrorRequestInvalid, request);
        return nil;
    }

    QLThumbnailRepresentationType type;
    if (options & QLThumbnailGenerationRequestRepresentationTypeThumbnail)
        type = QLThumbnailRepresentationTypeThumbnail;
    else if (options & QLThumbnailGenerationRequestRepresentationTypeLowQualityThumbnail)
        type = QLThumbnailRepresentationTypeLowQualityThumbnail;
    else
        type = QLThumbnailRepresentationTypeIcon;

    NSDictionary *parameters = @{
        (NSString *)kQLThumbnailOptionScaleFactorKey:@(scale),
        (NSString *)kQLThumbnailOptionIconModeKey:@(request.iconMode || type == QLThumbnailRepresentationTypeIcon),
    };
    CGImageRef image = QLThumbnailImageCreate(NULL, (CFURLRef)request.fileURL,
                                              size, (CFDictionaryRef)parameters);
    if (!image) {
        *error = thumbnailError(QLThumbnailErrorGenerationFailed, request);
        return nil;
    }

    QLThumbnailRepresentation *result = nil;
    if (fmin(CGImageGetWidth(image), CGImageGetHeight(image)) / scale >= request.minimumDimension)
        result = [[[QLThumbnailRepresentation alloc] initWithImage:image scale:scale type:type] autorelease];
    else
        *error = thumbnailError(QLThumbnailErrorGenerationFailed, request);
    CGImageRelease(image);
    return result;
}

@implementation QLThumbnailGenerator

+ (QLThumbnailGenerator *)sharedGenerator {
    static QLThumbnailGenerator *shared;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ shared = [[self alloc] init]; });
    return shared;
}

- (instancetype)init {
    self = [super init];
    if (self)
        _pendingRequests = [[NSMutableDictionary alloc] init];
    return self;
}

- (void)dealloc {
    [_pendingRequests release];
    [super dealloc];
}

- (void)generateBestRepresentationForRequest:(QLThumbnailGenerationRequest *)request
                          completionHandler:(void (^)(QLThumbnailRepresentation *, NSError *))handler {
    if (!handler)
        return;
    NSValue *key = [NSValue valueWithPointer:request];
    NSObject *ticket = [[[NSObject alloc] init] autorelease];
    @synchronized(self) {
        NSMutableSet *tickets = [_pendingRequests objectForKey:key];
        if (!tickets) {
            tickets = [NSMutableSet set];
            [_pendingRequests setObject:tickets forKey:key];
        }
        [tickets addObject:ticket];
    }
    QLThumbnailGenerationRequest *snapshot = [[request copy] autorelease];
    dispatch_async(dispatch_get_global_queue(DISPATCH_QUEUE_PRIORITY_DEFAULT, 0), ^{
        @autoreleasepool {
            NSError *error = nil;
            QLThumbnailRepresentation *representation = generateThumbnail(snapshot, &error);
            BOOL cancelled;
            @synchronized(self) {
                NSMutableSet *tickets = [_pendingRequests objectForKey:[NSValue valueWithPointer:request]];
                cancelled = ![tickets containsObject:ticket];
                [tickets removeObject:ticket];
                if (![tickets count])
                    [_pendingRequests removeObjectForKey:key];
            }
            if (cancelled)
                handler(nil, thumbnailError(QLThumbnailErrorRequestCancelled, snapshot));
            else
                handler(representation, error);
        }
    });
}

- (void)cancelRequest:(QLThumbnailGenerationRequest *)request {
    @synchronized(self) {
        [_pendingRequests removeObjectForKey:[NSValue valueWithPointer:request]];
    }
}
@end
