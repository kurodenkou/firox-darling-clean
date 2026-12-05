/*
 This file is part of Darling.

 Copyright (C) 2026 Darling Developers

 Darling is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.

 Darling is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with Darling.  If not, see <http://www.gnu.org/licenses/>.
*/

#import <NaturalLanguage/NLLanguageRecognizer.h>

@implementation NLLanguageRecognizer

@synthesize languageHints = _languageHints;
@synthesize languageConstraints = _languageConstraints;

+ (NLLanguage) dominantLanguageForString: (NSString *) string {
    return nil;
}

- (void) processString: (NSString *) string {
}

- (void) reset {
}

- (NLLanguage) dominantLanguage {
    return nil;
}

- (NSDictionary *) languageHypothesesWithMaximum: (NSUInteger) maxHypotheses {
    return [NSDictionary dictionary];
}

- (void) dealloc {
    [_languageHints release];
    [_languageConstraints release];
    [super dealloc];
}

// Anything else: log it and carry on
- (NSMethodSignature *) methodSignatureForSelector: (SEL) aSelector {
    return [super methodSignatureForSelector: aSelector] ?: [NSMethodSignature signatureWithObjCTypes: "v@:"];
}

- (void) forwardInvocation: (NSInvocation *) anInvocation {
    NSLog(@"Stub called: %@ in %@", NSStringFromSelector([anInvocation selector]), [self class]);
}

@end
