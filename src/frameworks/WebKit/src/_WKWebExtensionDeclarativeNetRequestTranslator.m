#import <WebKit/_WKWebExtensionDeclarativeNetRequestTranslator.h>

static NSString *urlPattern(NSString *filter)
{
    if (!filter.length)
        return @".*";
    NSMutableString *pattern = [NSMutableString string];
    NSUInteger start = 0, end = filter.length;
    if ([filter hasPrefix:@"||"]) {
        [pattern appendString:@"^[A-Za-z][A-Za-z0-9+.-]*://([^/?#@]*@)?([^./?#@:]+\\.)*"];
        start = 2;
    } else if ([filter hasPrefix:@"|"]) {
        [pattern appendString:@"^"];
        start = 1;
    }
    BOOL anchoredEnd = end > start && [filter hasSuffix:@"|"];
    if (anchoredEnd)
        --end;
    if (start == end)
        return nil;
    NSString *special = @"\\.[]{}()+?$|";
    for (NSUInteger index = start; index < end; index++) {
        unichar character = [filter characterAtIndex:index];
        if (character < 32 || character > 126)
            return nil;
        if (character == '*')
            [pattern appendString:@".*"];
        else if (character == '^')
            [pattern appendString:@"[^A-Za-z0-9_.%\\-]"];
        else {
            NSString *literal = [NSString stringWithCharacters:&character length:1];
            if ([special rangeOfString:literal].location != NSNotFound)
                [pattern appendString:@"\\"];
            [pattern appendString:literal];
        }
    }
    if (anchoredEnd)
        [pattern appendString:@"$"];
    return pattern;
}

static NSDictionary *translateRule(NSDictionary *rule)
{
    NSDictionary *action = rule[@"action"], *condition = rule[@"condition"];
    if (![action isKindOfClass:[NSDictionary class]] || ![condition isKindOfClass:[NSDictionary class]] ||
        action.count != 1)
        return nil;

    NSString *kind = action[@"type"];
    NSString *translatedAction;
    if ([kind isEqual:@"block"])
        translatedAction = @"block";
    else if ([kind isEqual:@"allow"])
        translatedAction = @"ignore-previous-rules";
    else if ([kind isEqual:@"upgradeScheme"])
        translatedAction = @"make-https";
    else
        return nil;

    NSSet *allowedKeys = [NSSet setWithArray:@[@"urlFilter", @"isUrlFilterCaseSensitive", @"resourceTypes", @"domainType"]];
    for (NSString *key in condition) {
        if (![allowedKeys containsObject:key])
            return nil;
    }
    NSString *filter = condition[@"urlFilter"];
    if (filter && ![filter isKindOfClass:[NSString class]])
        return nil;
    NSString *pattern = urlPattern(filter);
    if (!pattern)
        return nil;
    NSMutableDictionary *trigger = [NSMutableDictionary dictionaryWithObject:pattern forKey:@"url-filter"];
    NSNumber *caseSensitive = condition[@"isUrlFilterCaseSensitive"];
    if (caseSensitive && ![caseSensitive isKindOfClass:[NSNumber class]])
        return nil;
    if (caseSensitive.boolValue)
        trigger[@"url-filter-is-case-sensitive"] = @YES;

    NSArray *types = condition[@"resourceTypes"];
    if (![types isKindOfClass:[NSArray class]] || !types.count)
        return nil;
    NSDictionary *resourceNames = @{@"stylesheet": @"style-sheet", @"script": @"script",
        @"image": @"image", @"font": @"font", @"media": @"media", @"ping": @"ping",
        @"websocket": @"websocket"};
    NSMutableArray *resourceTypes = [NSMutableArray array];
    for (id type in types) {
        NSString *mapped = resourceNames[type];
        if (!mapped)
            return nil;
        if (![resourceTypes containsObject:mapped])
            [resourceTypes addObject:mapped];
    }
    trigger[@"resource-type"] = resourceTypes;

    NSString *domainType = condition[@"domainType"];
    if (domainType) {
        if (![domainType isEqual:@"firstParty"] && ![domainType isEqual:@"thirdParty"])
            return nil;
        trigger[@"load-type"] = @[[domainType isEqual:@"firstParty"] ? @"first-party" : @"third-party"];
    }
    return @{@"trigger": trigger, @"action": @{@"type": translatedAction}};
}

@implementation _WKWebExtensionDeclarativeNetRequestTranslator

+ (NSDictionary *)jsonObjectsFromData:(NSDictionary *)data errorStrings:(NSArray **)errors
{
    NSMutableDictionary *result = [NSMutableDictionary dictionary];
    NSMutableArray *problems = [NSMutableArray array];
    for (NSString *identifier in data) {
        NSData *source = data[identifier];
        id rules = [source isKindOfClass:[NSData class]]
            ? [NSJSONSerialization JSONObjectWithData:source options:0 error:NULL] : nil;
        if ([rules isKindOfClass:[NSArray class]])
            result[identifier] = rules;
        else
            [problems addObject:[NSString stringWithFormat:@"%@: expected a JSON array of rules", identifier]];
    }
    if (errors)
        *errors = problems;
    return result;
}

+ (NSArray *)translateRules:(NSDictionary *)ruleSets errorStrings:(NSArray **)errors
{
    NSMutableArray *problems = [NSMutableArray array];
    NSMutableArray *pending = [NSMutableArray array];
    for (NSString *identifier in [[ruleSets allKeys] sortedArrayUsingSelector:@selector(compare:)]) {
        NSArray *rules = ruleSets[identifier];
        if (![rules isKindOfClass:[NSArray class]]) {
            [problems addObject:[NSString stringWithFormat:@"%@: expected an array of rules", identifier]];
            continue;
        }
        for (id rule in rules) {
            NSDictionary *translated = [rule isKindOfClass:[NSDictionary class]] ? translateRule(rule) : nil;
            NSNumber *priority = [rule isKindOfClass:[NSDictionary class]] ? rule[@"priority"] : nil;
            if (!translated || (priority && (![priority isKindOfClass:[NSNumber class]] || priority.integerValue < 1))) {
                [problems addObject:[NSString stringWithFormat:@"%@: unsupported or invalid rule %@", identifier,
                    [rule isKindOfClass:[NSDictionary class]] ? (rule[@"id"] ?: @"") : @""]];
                continue;
            }
            NSString *kind = translated[@"action"][@"type"];
            NSInteger order = [kind isEqual:@"ignore-previous-rules"] ? 2 : ([kind isEqual:@"block"] ? 1 : 0);
            [pending addObject:@{@"rule": translated, @"priority": priority ?: @1, @"order": @(order)}];
            NSString *filter = rule[@"condition"][@"urlFilter"];
            if ([filter hasSuffix:@"^"] || [filter hasSuffix:@"^|"]) {
                // End-of-URL also matches a trailing separator in a declarative rule.
                NSUInteger suffix = [filter hasSuffix:@"^|"] ? 2 : 1;
                NSString *endFilter = [[filter substringToIndex:filter.length - suffix] stringByAppendingString:@"|"];
                NSString *endPattern = urlPattern(endFilter);
                if (endPattern) {
                    NSMutableDictionary *endTrigger = [NSMutableDictionary dictionaryWithDictionary:translated[@"trigger"]];
                    endTrigger[@"url-filter"] = endPattern;
                    NSDictionary *endRule = @{@"trigger": endTrigger, @"action": translated[@"action"]};
                    [pending addObject:@{@"rule": endRule, @"priority": priority ?: @1, @"order": @(order)}];
                }
            }
        }
    }
    [pending sortUsingComparator:^NSComparisonResult(NSDictionary *first, NSDictionary *second) {
        NSComparisonResult priority = [first[@"priority"] compare:second[@"priority"]];
        return priority == NSOrderedSame ? [first[@"order"] compare:second[@"order"]] : priority;
    }];
    NSMutableArray *translated = [NSMutableArray arrayWithCapacity:pending.count];
    for (NSDictionary *entry in pending)
        [translated addObject:entry[@"rule"]];
    if (errors)
        *errors = problems;
    return translated;
}

@end
