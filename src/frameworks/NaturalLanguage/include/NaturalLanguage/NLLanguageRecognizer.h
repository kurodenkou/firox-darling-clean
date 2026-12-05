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

#ifndef _NATURALLANGUAGE_NLLANGUAGERECOGNIZER_H_
#define _NATURALLANGUAGE_NLLANGUAGERECOGNIZER_H_

#import <Foundation/Foundation.h>

typedef NSString *NLLanguage;

// Identifies the language of text. There's no language model here: it never
// recognizes a language (dominantLanguage is nil, no hypotheses), which apps
// treat as text it couldn't identify.
@interface NLLanguageRecognizer : NSObject {
@private
    NSDictionary *_languageHints;
    NSArray *_languageConstraints;
}

+ (NLLanguage) dominantLanguageForString: (NSString *) string;

- (void) processString: (NSString *) string;
- (void) reset;
- (NSDictionary *) languageHypothesesWithMaximum: (NSUInteger) maxHypotheses;

@property (readonly, copy) NLLanguage dominantLanguage;
@property (copy) NSDictionary *languageHints;
@property (copy) NSArray *languageConstraints;

@end

#endif
