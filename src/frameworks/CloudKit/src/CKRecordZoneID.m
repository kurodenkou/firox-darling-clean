/*
 This file is part of Darling.

 Copyright (C) 2019 Lubos Dolezel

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

#import <CloudKit/CKRecordZoneID.h>
#import <CloudKit/CKRecordZone.h>

NSString *const CKCurrentUserDefaultName = @"__defaultOwner__";
NSString *const CKOwnerDefaultName = @"__defaultOwner__";

@implementation CKRecordZoneID

@synthesize zoneName = _zoneName;
@synthesize ownerName = _ownerName;

+ (BOOL) supportsSecureCoding {
    return YES;
}

- (instancetype) init {
    return [self initWithZoneName: CKRecordZoneDefaultName ownerName: CKCurrentUserDefaultName];
}

- (instancetype) initWithZoneName: (NSString *) zoneName ownerName: (NSString *) ownerName {
    if (!(self = [super init]))
        return nil;
    if (![zoneName isKindOfClass: [NSString class]] || ![zoneName length] ||
        ![ownerName isKindOfClass: [NSString class]] || ![ownerName length]) {
        [self release];
        [NSException raise: NSInvalidArgumentException format: @"A record zone requires a name and owner"];
        return nil;
    }
    _zoneName = [zoneName copy];
    _ownerName = [ownerName copy];
    return self;
}

- (instancetype) initWithCoder: (NSCoder *) coder {
    NSString *name = [coder decodeObjectOfClass: [NSString class] forKey: @"zoneName"];
    NSString *owner = [coder decodeObjectOfClass: [NSString class] forKey: @"ownerName"];
    if (![name length] || ![owner length]) {
        [self release];
        return nil;
    }
    return [self initWithZoneName: name ownerName: owner];
}

- (void) encodeWithCoder: (NSCoder *) coder {
    [coder encodeObject: _zoneName forKey: @"zoneName"];
    [coder encodeObject: _ownerName forKey: @"ownerName"];
}

- (id) copyWithZone: (NSZone *) zone {
    return [self retain];
}

- (BOOL) isEqual: (id) object {
    if (self == object)
        return YES;
    if (![object isKindOfClass: [CKRecordZoneID class]])
        return NO;
    CKRecordZoneID *other = object;
    return [_zoneName isEqualToString: other.zoneName] && [_ownerName isEqualToString: other.ownerName];
}

- (NSUInteger) hash {
    return 31 * [_zoneName hash] + [_ownerName hash];
}

- (void) dealloc {
    [_zoneName release];
    [_ownerName release];
    [super dealloc];
}

@end
