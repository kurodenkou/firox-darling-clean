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

#import <WebKit/WebArchive.h>
#import <WebKit/WebResource.h>
#import "WebResourcePrivate.h"

NSString *WebArchivePboardType = @"Apple Web Archive pasteboard type";

static NSString * const WebMainResourceKey = @"WebMainResource";
static NSString * const WebSubresourcesKey = @"WebSubresources";
static NSString * const WebSubframeArchivesKey = @"WebSubframeArchives";

// A web archive is a property list (binary, as Safari writes it) holding the
// main resource, its subresources and archives of any subframes.
@implementation WebArchive

@synthesize mainResource = _mainResource;
@synthesize subresources = _subresources;
@synthesize subframeArchives = _subframeArchives;

- (instancetype) init {
    return [self initWithMainResource: nil subresources: nil subframeArchives: nil];
}

- (instancetype) initWithMainResource: (WebResource *) mainResource
                         subresources: (NSArray *) subresources
                     subframeArchives: (NSArray *) subframeArchives
{
    self = [super init];
    if (self == nil)
        return nil;
    _mainResource = [mainResource retain];
    _subresources = [subresources copy];
    _subframeArchives = [subframeArchives copy];
    return self;
}

- (instancetype) _initWithPropertyList: (NSDictionary *) plist {
    if (![plist isKindOfClass: [NSDictionary class]]) {
        [self release];
        return nil;
    }

    WebResource *main = [[[WebResource alloc]
            _initWithPropertyList: [plist objectForKey: WebMainResourceKey]] autorelease];
    if (main == nil) {
        [self release];
        return nil;
    }

    NSMutableArray *subresources = [NSMutableArray array];
    id list = [plist objectForKey: WebSubresourcesKey];
    if ([list isKindOfClass: [NSArray class]]) {
        for (id entry in list) {
            WebResource *resource = [[WebResource alloc] _initWithPropertyList: entry];
            if (resource) {
                [subresources addObject: resource];
                [resource release];
            }
        }
    }

    NSMutableArray *subframes = [NSMutableArray array];
    list = [plist objectForKey: WebSubframeArchivesKey];
    if ([list isKindOfClass: [NSArray class]]) {
        for (id entry in list) {
            WebArchive *archive = [[WebArchive alloc] _initWithPropertyList: entry];
            if (archive) {
                [subframes addObject: archive];
                [archive release];
            }
        }
    }

    return [self initWithMainResource: main
                         subresources: subresources
                     subframeArchives: subframes];
}

- (instancetype) initWithData: (NSData *) data {
    if (data == nil) {
        [self release];
        return nil;
    }
    id plist = [NSPropertyListSerialization propertyListWithData: data
                                                         options: NSPropertyListImmutable
                                                          format: NULL
                                                           error: NULL];
    return [self _initWithPropertyList: plist];
}

- (NSDictionary *) _propertyListRepresentation {
    NSMutableDictionary *plist = [NSMutableDictionary dictionary];
    NSDictionary *main = [_mainResource _propertyListRepresentation];
    if (main)
        [plist setObject: main forKey: WebMainResourceKey];

    if ([_subresources count]) {
        NSMutableArray *list = [NSMutableArray array];
        for (WebResource *resource in _subresources)
            [list addObject: [resource _propertyListRepresentation]];
        [plist setObject: list forKey: WebSubresourcesKey];
    }
    if ([_subframeArchives count]) {
        NSMutableArray *list = [NSMutableArray array];
        for (WebArchive *archive in _subframeArchives)
            [list addObject: [archive _propertyListRepresentation]];
        [plist setObject: list forKey: WebSubframeArchivesKey];
    }
    return plist;
}

- (NSData *) data {
    return [NSPropertyListSerialization
            dataWithPropertyList: [self _propertyListRepresentation]
                          format: NSPropertyListBinaryFormat_v1_0
                         options: 0
                           error: NULL];
}

- (void) dealloc {
    [_mainResource release];
    [_subresources release];
    [_subframeArchives release];
    [super dealloc];
}

- (id) copyWithZone: (NSZone *) zone {
    return [self retain]; // immutable
}

- (void) encodeWithCoder: (NSCoder *) coder {
    [coder encodeObject: _mainResource forKey: WebMainResourceKey];
    [coder encodeObject: _subresources forKey: WebSubresourcesKey];
    [coder encodeObject: _subframeArchives forKey: WebSubframeArchivesKey];
}

- (instancetype) initWithCoder: (NSCoder *) coder {
    return [self initWithMainResource: [coder decodeObjectForKey: WebMainResourceKey]
                         subresources: [coder decodeObjectForKey: WebSubresourcesKey]
                     subframeArchives: [coder decodeObjectForKey: WebSubframeArchivesKey]];
}

@end
