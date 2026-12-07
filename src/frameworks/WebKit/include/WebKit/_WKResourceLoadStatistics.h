#ifndef DARLING_WKRESOURCELOADSTATISTICS_H
#define DARLING_WKRESOURCELOADSTATISTICS_H

#import <Foundation/Foundation.h>

@interface _WKResourceLoadStatisticsFirstParty : NSObject {
    NSString *_firstPartyDomain;
    BOOL _storageAccess;
    NSTimeInterval _timeLastUpdated;
}
@property (readonly, copy) NSString *firstPartyDomain;
@property (readonly) BOOL storageAccess;
@property (readonly) BOOL thirdPartyStorageAccessGranted;
@property (readonly) NSTimeInterval timeLastUpdated;
- (instancetype)initWithDomain:(NSString *)domain storageAccess:(BOOL)access updated:(NSTimeInterval)updated;
@end

@interface _WKResourceLoadStatisticsThirdParty : NSObject {
    NSString *_thirdPartyDomain;
    NSArray *_underFirstParties;
}
@property (readonly, copy) NSString *thirdPartyDomain;
@property (readonly, copy) NSArray<_WKResourceLoadStatisticsFirstParty *> *underFirstParties;
- (instancetype)initWithDomain:(NSString *)domain firstParties:(NSArray *)parties;
@end

#endif
