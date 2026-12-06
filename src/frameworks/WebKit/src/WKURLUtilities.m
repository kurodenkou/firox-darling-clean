#import <Foundation/Foundation.h>

@interface NSURL (DarlingWebKitURLUtilities)
+ (NSURL *)_webkit_URLWithUserTypedString:(NSString *)string;
@end

@implementation NSURL (DarlingWebKitURLUtilities)

+ (NSURL *)_webkit_URLWithUserTypedString:(NSString *)string
{
    NSString *trimmed = [string stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]];
    if (!trimmed || [trimmed hasPrefix:@"/"])
        return nil;

    NSData *input = [trimmed dataUsingEncoding:NSUTF8StringEncoding];
    if (!input || input.length > NSUIntegerMax / 3)
        return nil;

    static const char hex[] = "0123456789ABCDEF";
    NSMutableData *escaped = [NSMutableData dataWithCapacity:input.length];
    const unsigned char *bytes = input.bytes;
    for (NSUInteger i = 0; i < input.length; ++i) {
        unsigned char byte = bytes[i];
        if (byte <= 0x20 || byte >= 0x7f) {
            char sequence[] = {'%', hex[byte >> 4], hex[byte & 15]};
            [escaped appendBytes:sequence length:sizeof(sequence)];
        } else {
            [escaped appendBytes:&byte length:1];
        }
    }
    NSString *encoded = [[[NSString alloc] initWithData:escaped encoding:NSASCIIStringEncoding] autorelease];
    NSURL *url = [self URLWithString:encoded];
    NSString *scheme = url.scheme.lowercaseString;
    if (([scheme isEqualToString:@"http"] || [scheme isEqualToString:@"https"]) && !url.host.length)
        return nil;
    return url;
}

@end
