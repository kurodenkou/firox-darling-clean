#import <WebKit/_WKTextManipulation.h>

NSString *const _WKTextManipulationItemErrorDomain = @"WKTextManipulationItemErrorDomain";
NSString *const _WKTextManipulationItemErrorItemKey = @"WKTextManipulationItemErrorItem";

static BOOL equalObjects(id first, id second)
{
    return first == second || [first isEqual:second];
}

@implementation _WKTextManipulationExclusionRule
@synthesize isExclusion = _isExclusion, elementName = _elementName, attributeName = _attributeName;
@synthesize attributeValue = _attributeValue, className = _className;

- (instancetype)initExclusion:(BOOL)exclusion forElement:(NSString *)element
{
    if ((self = [super init])) {
        _isExclusion = exclusion;
        _elementName = [element copy];
    }
    return self;
}

- (instancetype)initExclusion:(BOOL)exclusion forAttribute:(NSString *)name value:(NSString *)value
{
    if ((self = [super init])) {
        _isExclusion = exclusion;
        _attributeName = [name copy];
        _attributeValue = [value copy];
    }
    return self;
}

- (instancetype)initExclusion:(BOOL)exclusion forClass:(NSString *)name
{
    if ((self = [super init])) {
        _isExclusion = exclusion;
        _className = [name copy];
    }
    return self;
}

- (void)dealloc
{
    [_elementName release];
    [_attributeName release];
    [_attributeValue release];
    [_className release];
    [super dealloc];
}
@end

@implementation _WKTextManipulationConfiguration
@synthesize exclusionRules = _exclusionRules, includeSubframes = _includeSubframes;
- (void)dealloc { [_exclusionRules release]; [super dealloc]; }
@end

@implementation _WKTextManipulationToken
@synthesize identifier = _identifier, content = _content, excluded = _excluded, userInfo = _userInfo;

- (BOOL)isEqualToTextManipulationToken:(_WKTextManipulationToken *)other includingContentEquality:(BOOL)compareContent
{
    return other && equalObjects(self.identifier, other.identifier) && self.excluded == other.excluded &&
        (!compareContent || equalObjects(self.content, other.content));
}

- (void)dealloc
{
    [_identifier release];
    [_content release];
    [_userInfo release];
    [super dealloc];
}
@end

@implementation _WKTextManipulationItem
@synthesize identifier = _identifier, tokens = _tokens, isSubframe = _isSubframe, isCrossSiteSubframe = _isCrossSiteSubframe;

- (instancetype)initWithIdentifier:(NSString *)identifier tokens:(NSArray *)tokens
{
    return [self initWithIdentifier:identifier tokens:tokens isSubframe:NO isCrossSiteSubframe:NO];
}

- (instancetype)initWithIdentifier:(NSString *)identifier tokens:(NSArray *)tokens
                        isSubframe:(BOOL)subframe isCrossSiteSubframe:(BOOL)crossSite
{
    if ((self = [super init])) {
        _identifier = [identifier copy];
        _tokens = [tokens copy];
        _isSubframe = subframe;
        _isCrossSiteSubframe = crossSite;
    }
    return self;
}

- (BOOL)isEqualToTextManipulationItem:(_WKTextManipulationItem *)other includingContentEquality:(BOOL)compareContent
{
    if (!other || !equalObjects(self.identifier, other.identifier) || self.tokens.count != other.tokens.count)
        return NO;
    for (NSUInteger index = 0; index < self.tokens.count; index++) {
        if (![self.tokens[index] isEqualToTextManipulationToken:other.tokens[index] includingContentEquality:compareContent])
            return NO;
    }
    return YES;
}

- (void)dealloc
{
    [_identifier release];
    [_tokens release];
    [super dealloc];
}
@end
