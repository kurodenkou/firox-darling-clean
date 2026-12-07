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

#import <CloudKit/CKRecordZone.h>

NSString *const CKRecordZoneDefaultName = @"_defaultZone";

@implementation CKRecordZone

@synthesize zoneID = _zoneID;

+ (BOOL) supportsSecureCoding {
    return YES;
}

+ (instancetype) defaultRecordZone {
    return [[[self alloc] initWithZoneName: CKRecordZoneDefaultName] autorelease];
}

- (instancetype) init {
    return [self initWithZoneName: CKRecordZoneDefaultName];
}

- (instancetype) initWithZoneName: (NSString *) zoneName {
    CKRecordZoneID *zoneID = [[[CKRecordZoneID alloc] initWithZoneName: zoneName
        ownerName: CKCurrentUserDefaultName] autorelease];
    return [self initWithZoneID: zoneID];
}

- (instancetype) initWithZoneID: (CKRecordZoneID *) zoneID {
    if (!(self = [super init]))
        return nil;
    if (![zoneID isKindOfClass: [CKRecordZoneID class]]) {
        [self release];
        [NSException raise: NSInvalidArgumentException format: @"Expected a CKRecordZoneID"];
        return nil;
    }
    _zoneID = [zoneID copy];
    return self;
}

- (instancetype) initWithCoder: (NSCoder *) coder {
    CKRecordZoneID *zoneID = [coder decodeObjectOfClass: [CKRecordZoneID class] forKey: @"zoneID"];
    if (!zoneID) {
        [self release];
        return nil;
    }
    return [self initWithZoneID: zoneID];
}

- (void) encodeWithCoder: (NSCoder *) coder {
    [coder encodeObject: _zoneID forKey: @"zoneID"];
}

- (id) copyWithZone: (NSZone *) zone {
    return [self retain];
}

- (CKRecordZoneCapabilities) capabilities {
    return 0;
}

- (void) dealloc {
    [_zoneID release];
    [super dealloc];
}

@end
