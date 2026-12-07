#import <Foundation/Foundation.h>

typedef NS_ENUM(NSUInteger, AXCustomContentImportance) {
    AXCustomContentImportanceDefault = 0,
    AXCustomContentImportanceHigh = 1,
};

@interface AXCustomContent : NSObject <NSCopying, NSSecureCoding> {
@private
    NSAttributedString *_attributedLabel;
    NSAttributedString *_attributedValue;
    AXCustomContentImportance _importance;
}

@property(nonatomic, readonly, copy) NSString *label;
@property(nonatomic, readonly, copy) NSString *value;
@property(nonatomic, readonly, copy) NSAttributedString *attributedLabel;
@property(nonatomic, readonly, copy) NSAttributedString *attributedValue;
@property(nonatomic) AXCustomContentImportance importance;

+ (instancetype)customContentWithLabel:(NSString *)label value:(NSString *)value;
+ (instancetype)customContentWithAttributedLabel:(NSAttributedString *)label
                                 attributedValue:(NSAttributedString *)value;

@end

typedef NSArray<AXCustomContent *> * (^AXCustomContentReturnBlock)(void);

@protocol AXCustomContentProvider <NSObject>
@property(nonatomic, copy) NSArray<AXCustomContent *> *accessibilityCustomContent;
@optional
@property(nonatomic, copy) AXCustomContentReturnBlock accessibilityCustomContentBlock;
@end
