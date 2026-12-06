#ifndef DARLING_WKTEXTMANIPULATION_H
#define DARLING_WKTEXTMANIPULATION_H

#import <Foundation/Foundation.h>

@class WKWebView;

@interface _WKTextManipulationExclusionRule : NSObject {
    BOOL _isExclusion;
    NSString *_elementName, *_attributeName, *_attributeValue, *_className;
}
@property (readonly) BOOL isExclusion;
@property (readonly) NSString *elementName, *attributeName, *attributeValue, *className;
- (instancetype)initExclusion:(BOOL)exclusion forElement:(NSString *)element;
- (instancetype)initExclusion:(BOOL)exclusion forAttribute:(NSString *)name value:(NSString *)value;
- (instancetype)initExclusion:(BOOL)exclusion forClass:(NSString *)name;
@end

@interface _WKTextManipulationConfiguration : NSObject {
    NSArray *_exclusionRules;
    BOOL _includeSubframes;
}
@property (nonatomic, copy) NSArray<_WKTextManipulationExclusionRule *> *exclusionRules;
@property (nonatomic) BOOL includeSubframes;
@end

@interface _WKTextManipulationToken : NSObject {
    NSString *_identifier, *_content;
    NSDictionary *_userInfo;
    BOOL _excluded;
}
@property (nonatomic, copy) NSString *identifier, *content;
@property (nonatomic, copy) NSDictionary *userInfo;
@property (nonatomic, getter=isExcluded) BOOL excluded;
- (BOOL)isEqualToTextManipulationToken:(_WKTextManipulationToken *)other includingContentEquality:(BOOL)compareContent;
@end

@interface _WKTextManipulationItem : NSObject {
    NSString *_identifier;
    NSArray *_tokens;
    BOOL _isSubframe, _isCrossSiteSubframe;
}
@property (readonly, copy) NSString *identifier;
@property (readonly, copy) NSArray<_WKTextManipulationToken *> *tokens;
@property (readonly) BOOL isSubframe, isCrossSiteSubframe;
- (instancetype)initWithIdentifier:(NSString *)identifier tokens:(NSArray *)tokens;
- (instancetype)initWithIdentifier:(NSString *)identifier tokens:(NSArray *)tokens
                        isSubframe:(BOOL)subframe isCrossSiteSubframe:(BOOL)crossSite;
- (BOOL)isEqualToTextManipulationItem:(_WKTextManipulationItem *)other includingContentEquality:(BOOL)compareContent;
@end

FOUNDATION_EXPORT NSString *const _WKTextManipulationItemErrorDomain;
FOUNDATION_EXPORT NSString *const _WKTextManipulationItemErrorItemKey;

@protocol _WKTextManipulationDelegate <NSObject>
@optional
- (void)_webView:(WKWebView *)view didFindTextManipulationItem:(_WKTextManipulationItem *)item;
- (void)_webView:(WKWebView *)view didFindTextManipulationItems:(NSArray<_WKTextManipulationItem *> *)items;
@end

#endif
