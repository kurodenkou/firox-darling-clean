#import <Accessibility/Accessibility.h>
#import <dispatch/dispatch.h>

NSString *const AXPrefersNonBlinkingTextInsertionIndicatorDidChangeNotification =
        @"AXPrefersNonBlinkingTextInsertionIndicatorDidChangeNotification";

static BOOL prefersNonBlinkingCursor(NSUserDefaults *defaults) {
    NSNumber *offPeriod = [defaults objectForKey:@"NSTextInsertionPointBlinkPeriodOff"];
    return [offPeriod isKindOfClass:[NSNumber class]] && [offPeriod doubleValue] == 0;
}

BOOL AXPrefersNonBlinkingTextInsertionIndicator(void) {
    static dispatch_once_t once;
    NSUserDefaults *defaults = [NSUserDefaults standardUserDefaults];
    dispatch_once(&once, ^{
        __block BOOL lastValue = prefersNonBlinkingCursor(defaults);
        [[NSNotificationCenter defaultCenter] addObserverForName:NSUserDefaultsDidChangeNotification
                                                          object:defaults
                                                           queue:[NSOperationQueue mainQueue]
                                                      usingBlock:^(NSNotification *notification) {
            BOOL value = prefersNonBlinkingCursor(defaults);
            if (value != lastValue) {
                lastValue = value;
                [[NSNotificationCenter defaultCenter]
                        postNotificationName:AXPrefersNonBlinkingTextInsertionIndicatorDidChangeNotification
                                      object:nil];
            }
        }];
    });
    return prefersNonBlinkingCursor(defaults);
}
