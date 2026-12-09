#ifndef DARLING_WKDECLARATIVENETREQUESTTRANSLATOR_H
#define DARLING_WKDECLARATIVENETREQUESTTRANSLATOR_H

#import <Foundation/Foundation.h>

@interface _WKWebExtensionDeclarativeNetRequestTranslator : NSObject
+ (NSArray<NSDictionary *> *)translateRules:(NSDictionary<NSString *, NSArray<NSDictionary *> *> *)ruleSets
                              errorStrings:(NSArray<NSString *> **)errors;
+ (NSDictionary<NSString *, NSArray<NSDictionary *> *> *)jsonObjectsFromData:(NSDictionary<NSString *, NSData *> *)data
                                                                errorStrings:(NSArray<NSString *> **)errors;
@end

#endif
