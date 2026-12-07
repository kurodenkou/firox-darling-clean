#import <CoreHaptics/CoreHaptics.h>
#include <math.h>

CHHapticEventType const CHHapticEventTypeHapticTransient = @"HapticTransient";
CHHapticEventType const CHHapticEventTypeHapticContinuous = @"HapticContinuous";
CHHapticEventParameterID const CHHapticEventParameterIDHapticIntensity = @"HapticIntensity";
CHHapticEventParameterID const CHHapticEventParameterIDHapticSharpness = @"HapticSharpness";
CHHapticDynamicParameterID const CHHapticDynamicParameterIDHapticIntensityControl = @"HapticIntensityControl";
CHHapticDynamicParameterID const CHHapticDynamicParameterIDHapticSharpnessControl = @"HapticSharpnessControl";
NSString *const CoreHapticsErrorDomain = @"com.apple.CoreHaptics";

@implementation CHHapticEventParameter
@synthesize parameterID = _parameterID;
@synthesize value = _value;

- (instancetype)initWithParameterID:(CHHapticEventParameterID)parameterID value:(float)value {
    self = [super init];
    if (self) {
        _parameterID = [parameterID copy];
        _value = value;
    }
    return self;
}

- (void)dealloc {
    [_parameterID release];
    [super dealloc];
}
@end

@implementation CHHapticDynamicParameter
@synthesize parameterID = _parameterID;
@synthesize value = _value;
@synthesize relativeTime = _relativeTime;

- (instancetype)initWithParameterID:(CHHapticDynamicParameterID)parameterID
                             value:(float)value
                      relativeTime:(NSTimeInterval)time {
    self = [super init];
    if (self) {
        _parameterID = [parameterID copy];
        _value = value;
        _relativeTime = time;
    }
    return self;
}

- (void)dealloc {
    [_parameterID release];
    [super dealloc];
}
@end

@implementation CHHapticEvent
@synthesize type = _type;
@synthesize eventParameters = _eventParameters;
@synthesize relativeTime = _relativeTime;
@synthesize duration = _duration;

- (instancetype)initWithEventType:(CHHapticEventType)type
                       parameters:(NSArray<CHHapticEventParameter *> *)parameters
                     relativeTime:(NSTimeInterval)time {
    return [self initWithEventType:type parameters:parameters relativeTime:time duration:0];
}

- (instancetype)initWithEventType:(CHHapticEventType)type
                       parameters:(NSArray<CHHapticEventParameter *> *)parameters
                     relativeTime:(NSTimeInterval)time
                         duration:(NSTimeInterval)duration {
    self = [super init];
    if (self) {
        _type = [type copy];
        _eventParameters = [(parameters ?: @[]) copy];
        _relativeTime = time;
        _duration = duration;
    }
    return self;
}

- (void)dealloc {
    [_type release];
    [_eventParameters release];
    [super dealloc];
}
@end

@implementation CHHapticPattern
@synthesize duration = _duration;

- (instancetype)initWithEvents:(NSArray<CHHapticEvent *> *)events
                    parameters:(NSArray<CHHapticDynamicParameter *> *)parameters
                         error:(NSError **)error {
    self = [super init];
    if (!self)
        return nil;

    NSMutableArray *entries = [NSMutableArray array];
    NSString *reason = nil;
    for (CHHapticEvent *event in events) {
        if (![event isKindOfClass:[CHHapticEvent class]] ||
            (![event.type isEqualToString:CHHapticEventTypeHapticContinuous] &&
             ![event.type isEqualToString:CHHapticEventTypeHapticTransient])) {
            reason = @"Unsupported haptic event type.";
            break;
        }
        NSTimeInterval end = event.relativeTime + event.duration;
        if (!isfinite(end) || event.relativeTime < 0 || event.duration < 0) {
            reason = @"Invalid haptic event time or duration.";
            break;
        }
        NSMutableArray *eventParameters = [NSMutableArray array];
        for (CHHapticEventParameter *parameter in event.eventParameters) {
            if (![parameter isKindOfClass:[CHHapticEventParameter class]] ||
                ![parameter.parameterID length] || !isfinite(parameter.value)) {
                reason = @"Invalid haptic event parameter.";
                break;
            }
            [eventParameters addObject:@{@"ParameterID":parameter.parameterID, @"ParameterValue":@(parameter.value)}];
        }
        if (reason)
            break;
        [entries addObject:@{@"Event":@{@"EventType":event.type, @"Time":@(event.relativeTime),
                                       @"EventDuration":@(event.duration), @"EventParameters":[NSArray arrayWithArray:eventParameters]}}];
        _duration = MAX(_duration, end);
    }

    if (!reason) {
        for (CHHapticDynamicParameter *parameter in parameters) {
            if (![parameter isKindOfClass:[CHHapticDynamicParameter class]] ||
                ![parameter.parameterID length] || !isfinite(parameter.value) ||
                !isfinite(parameter.relativeTime) || parameter.relativeTime < 0) {
                reason = @"Invalid dynamic haptic parameter.";
                break;
            }
            [entries addObject:@{@"Parameter":@{@"ParameterID":parameter.parameterID,
                                               @"ParameterValue":@(parameter.value),
                                               @"Time":@(parameter.relativeTime)}}];
            _duration = MAX(_duration, parameter.relativeTime);
        }
    }

    if (reason) {
        if (error)
            *error = [NSError errorWithDomain:CoreHapticsErrorDomain
                                         code:CHHapticErrorCodeInvalidPatternData
                                     userInfo:@{NSLocalizedDescriptionKey:reason}];
        [self release];
        return nil;
    }

    _pattern = [@{@"Version":@1, @"Pattern":[NSArray arrayWithArray:entries]} copy];
    return self;
}

- (NSDictionary *)exportDictionaryAndReturnError:(NSError **)error {
    return _pattern;
}

- (void)dealloc {
    [_pattern release];
    [super dealloc];
}
@end
