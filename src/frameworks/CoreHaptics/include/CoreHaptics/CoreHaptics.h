#import <Foundation/Foundation.h>

typedef NSString *CHHapticEventType;
typedef NSString *CHHapticEventParameterID;
typedef NSString *CHHapticDynamicParameterID;

FOUNDATION_EXPORT CHHapticEventType const CHHapticEventTypeHapticTransient;
FOUNDATION_EXPORT CHHapticEventType const CHHapticEventTypeHapticContinuous;
FOUNDATION_EXPORT CHHapticEventParameterID const CHHapticEventParameterIDHapticIntensity;
FOUNDATION_EXPORT CHHapticEventParameterID const CHHapticEventParameterIDHapticSharpness;
FOUNDATION_EXPORT CHHapticDynamicParameterID const CHHapticDynamicParameterIDHapticIntensityControl;
FOUNDATION_EXPORT CHHapticDynamicParameterID const CHHapticDynamicParameterIDHapticSharpnessControl;
FOUNDATION_EXPORT NSString *const CoreHapticsErrorDomain;

typedef NS_ENUM(NSInteger, CHHapticErrorCode) {
    CHHapticErrorCodeInvalidPatternData = -4813,
};

@interface CHHapticEventParameter : NSObject {
@private
    CHHapticEventParameterID _parameterID;
    float _value;
}
@property(nonatomic, readonly, copy) CHHapticEventParameterID parameterID;
@property(nonatomic) float value;
- (instancetype)initWithParameterID:(CHHapticEventParameterID)parameterID value:(float)value;
@end

@interface CHHapticDynamicParameter : NSObject {
@private
    CHHapticDynamicParameterID _parameterID;
    float _value;
    NSTimeInterval _relativeTime;
}
@property(nonatomic, readonly, copy) CHHapticDynamicParameterID parameterID;
@property(nonatomic) float value;
@property(nonatomic) NSTimeInterval relativeTime;
- (instancetype)initWithParameterID:(CHHapticDynamicParameterID)parameterID
                             value:(float)value
                      relativeTime:(NSTimeInterval)time;
@end

@interface CHHapticEvent : NSObject {
@private
    CHHapticEventType _type;
    NSArray<CHHapticEventParameter *> *_eventParameters;
    NSTimeInterval _relativeTime;
    NSTimeInterval _duration;
}
@property(nonatomic, readonly, copy) CHHapticEventType type;
@property(nonatomic, readonly, copy) NSArray<CHHapticEventParameter *> *eventParameters;
@property(nonatomic) NSTimeInterval relativeTime;
@property(nonatomic) NSTimeInterval duration;
- (instancetype)initWithEventType:(CHHapticEventType)type
                       parameters:(NSArray<CHHapticEventParameter *> *)parameters
                     relativeTime:(NSTimeInterval)time;
- (instancetype)initWithEventType:(CHHapticEventType)type
                       parameters:(NSArray<CHHapticEventParameter *> *)parameters
                     relativeTime:(NSTimeInterval)time
                         duration:(NSTimeInterval)duration;
@end

@interface CHHapticPattern : NSObject {
@private
    NSDictionary *_pattern;
    NSTimeInterval _duration;
}
@property(nonatomic, readonly) NSTimeInterval duration;
- (instancetype)initWithEvents:(NSArray<CHHapticEvent *> *)events
                    parameters:(NSArray<CHHapticDynamicParameter *> *)parameters
                         error:(NSError **)error;
- (NSDictionary *)exportDictionaryAndReturnError:(NSError **)error;
@end
