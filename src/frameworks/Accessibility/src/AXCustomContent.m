#import <Accessibility/AXCustomContent.h>

@interface AXCustomContent ()
- (instancetype)initWithAttributedLabel:(NSAttributedString *)label
                        attributedValue:(NSAttributedString *)value;
@end

@implementation AXCustomContent

@synthesize attributedLabel = _attributedLabel;
@synthesize attributedValue = _attributedValue;
@synthesize importance = _importance;

+ (instancetype)customContentWithLabel:(NSString *)label value:(NSString *)value {
    NSAttributedString *attributedLabel = [[[NSAttributedString alloc] initWithString:label] autorelease];
    NSAttributedString *attributedValue = [[[NSAttributedString alloc] initWithString:value] autorelease];
    return [self customContentWithAttributedLabel:attributedLabel attributedValue:attributedValue];
}

+ (instancetype)customContentWithAttributedLabel:(NSAttributedString *)label
                                 attributedValue:(NSAttributedString *)value {
    return [[[self alloc] initWithAttributedLabel:label attributedValue:value] autorelease];
}

- (instancetype)initWithAttributedLabel:(NSAttributedString *)label
                        attributedValue:(NSAttributedString *)value {
    self = [super init];
    if (self) {
        _attributedLabel = [label copy];
        _attributedValue = [value copy];
    }
    return self;
}

- (void)dealloc {
    [_attributedLabel release];
    [_attributedValue release];
    [super dealloc];
}

- (NSString *)label { return [_attributedLabel string]; }
- (NSString *)value { return [_attributedValue string]; }

- (id)copyWithZone:(NSZone *)zone {
    AXCustomContent *copy = [[[self class] allocWithZone:zone]
            initWithAttributedLabel:_attributedLabel attributedValue:_attributedValue];
    copy.importance = self.importance;
    return copy;
}

+ (BOOL)supportsSecureCoding { return YES; }

static void encodeText(NSCoder *coder, NSAttributedString *text, NSString *key) {
    NSUInteger index = 0;
    while (index < [text length]) {
        NSRange range;
        NSDictionary *attributes = [text attributesAtIndex:index effectiveRange:&range];
        if ([attributes count]) {
            [coder encodeObject:text forKey:key];
            return;
        }
        index = NSMaxRange(range);
    }
    [coder encodeObject:[text string] forKey:key];
}

static NSAttributedString *decodeText(NSCoder *coder, NSString *key) {
    NSSet *classes = [NSSet setWithObjects:[NSAttributedString class], [NSString class], nil];
    id text = [coder decodeObjectOfClasses:classes forKey:key];
    if ([text isKindOfClass:[NSString class]])
        return [[[NSAttributedString alloc] initWithString:text] autorelease];
    return text;
}

- (void)encodeWithCoder:(NSCoder *)coder {
    encodeText(coder, _attributedLabel, @"attributedLabel");
    encodeText(coder, _attributedValue, @"attributedValue");
    [coder encodeInteger:_importance forKey:@"importance"];
}

- (instancetype)initWithCoder:(NSCoder *)coder {
    NSAttributedString *label = decodeText(coder, @"attributedLabel");
    NSAttributedString *value = decodeText(coder, @"attributedValue");
    if (!label || !value) {
        [self release];
        return nil;
    }
    self = [self initWithAttributedLabel:label attributedValue:value];
    if (self)
        _importance = [coder decodeIntegerForKey:@"importance"];
    return self;
}

@end
