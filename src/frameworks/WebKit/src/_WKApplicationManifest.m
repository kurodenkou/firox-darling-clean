/*
 This file is part of Darling.

 Copyright (C) 2017 Lubos Dolezel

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

#import <WebKit/_WKApplicationManifest.h>

static NSString *manifestString(NSDictionary *members, NSString *key)
{
    id value = [members objectForKey:key];
    return [value isKindOfClass:[NSString class]] ? value : nil;
}

static NSArray *manifestTokens(NSString *value)
{
    NSMutableArray *tokens = [NSMutableArray array];
    for (NSString *token in [[value lowercaseString] componentsSeparatedByCharactersInSet:
                             [NSCharacterSet whitespaceAndNewlineCharacterSet]]) {
        if ([token length] && ![tokens containsObject:token])
            [tokens addObject:token];
    }
    return tokens;
}

@implementation _WKApplicationManifestIcon

@synthesize src = _src, sizes = _sizes, type = _type, purposes = _purposes;

- (instancetype)initWithMembers:(NSDictionary *)members baseURL:(NSURL *)baseURL
{
    NSString *source = manifestString(members, @"src");
    NSURL *url = source.length ? [[NSURL URLWithString:source relativeToURL:baseURL] absoluteURL] : nil;
    if (!url.scheme) {
        [self release];
        return nil;
    }
    self = [super init];
    if (self) {
        _src = [url copy];
        _sizes = [manifestTokens(manifestString(members, @"sizes")) copy];
        _type = [manifestString(members, @"type") copy];
        NSString *purpose = manifestString(members, @"purpose");
        NSDictionary *values = @{@"any": @1, @"monochrome": @2, @"maskable": @4};
        NSMutableArray *purposes = [NSMutableArray array];
        for (NSString *token in manifestTokens(purpose)) {
            NSNumber *value = values[token];
            if (value)
                [purposes addObject:value];
        }
        if (!purposes.count)
            [purposes addObject:@1];
        _purposes = [purposes copy];
    }
    return self;
}

+ (BOOL)supportsSecureCoding { return YES; }

- (instancetype)initWithCoder:(NSCoder *)coder
{
    self = [super init];
    if (self) {
        _src = [[coder decodeObjectOfClass:[NSURL class] forKey:@"src"] copy];
        _sizes = [[coder decodeObjectOfClasses:[NSSet setWithObjects:[NSArray class], [NSString class], nil]
                                        forKey:@"sizes"] copy];
        _type = [[coder decodeObjectOfClass:[NSString class] forKey:@"type"] copy];
        _purposes = [[coder decodeObjectOfClasses:[NSSet setWithObjects:[NSArray class], [NSNumber class], nil]
                                           forKey:@"purposes"] copy];
    }
    return self;
}

- (void)encodeWithCoder:(NSCoder *)coder
{
    [coder encodeObject:_src forKey:@"src"];
    [coder encodeObject:_sizes forKey:@"sizes"];
    [coder encodeObject:_type forKey:@"type"];
    [coder encodeObject:_purposes forKey:@"purposes"];
}

- (void)dealloc
{
    [_src release];
    [_sizes release];
    [_type release];
    [_purposes release];
    [super dealloc];
}

@end

@implementation _WKApplicationManifest

@synthesize manifestURL = _manifestURL, icons = _icons;

- (instancetype)initWithJSONData:(NSData *)data manifestURL:(NSURL *)manifestURL documentURL:(NSURL *)documentURL
{
    id members = data ? [NSJSONSerialization JSONObjectWithData:data options:0 error:NULL] : nil;
    if (![members isKindOfClass:[NSDictionary class]]) {
        [self release];
        return nil;
    }
    self = [super init];
    if (self) {
        _data = [data copy];
        _members = [members copy];
        _manifestURL = [manifestURL copy];
        _documentURL = [documentURL copy];
        NSMutableArray *icons = [NSMutableArray array];
        id entries = [_members objectForKey:@"icons"];
        if ([entries isKindOfClass:[NSArray class]]) {
            for (id entry in entries) {
                if (![entry isKindOfClass:[NSDictionary class]])
                    continue;
                _WKApplicationManifestIcon *icon = [[_WKApplicationManifestIcon alloc]
                    initWithMembers:entry baseURL:_manifestURL];
                if (icon) {
                    [icons addObject:icon];
                    [icon release];
                }
            }
        }
        _icons = [icons copy];
    }
    return self;
}

- (NSString *)rawJSON { return [[[NSString alloc] initWithData:_data encoding:NSUTF8StringEncoding] autorelease]; }
- (NSString *)name { return manifestString(_members, @"name"); }
- (NSString *)shortName { return manifestString(_members, @"short_name"); }
- (NSString *)applicationDescription { return manifestString(_members, @"description"); }

- (NSURL *)startURL
{
    NSString *path = manifestString(_members, @"start_url");
    if (!path.length)
        return _documentURL;
    NSURL *url = [[NSURL URLWithString:path relativeToURL:_manifestURL] absoluteURL];
    if (![[url scheme] isEqual:[_documentURL scheme]] ||
        ![[url host] isEqual:[_documentURL host]] ||
        !([[url port] isEqual:[_documentURL port]] || (![url port] && ![_documentURL port])))
        return _documentURL;
    return url;
}

+ (BOOL)supportsSecureCoding { return YES; }

- (instancetype)initWithCoder:(NSCoder *)coder
{
    return [self initWithJSONData:[coder decodeObjectOfClass:[NSData class] forKey:@"data"]
                     manifestURL:[coder decodeObjectOfClass:[NSURL class] forKey:@"manifestURL"]
                     documentURL:[coder decodeObjectOfClass:[NSURL class] forKey:@"documentURL"]];
}

- (void)encodeWithCoder:(NSCoder *)coder
{
    [coder encodeObject:_data forKey:@"data"];
    [coder encodeObject:_manifestURL forKey:@"manifestURL"];
    [coder encodeObject:_documentURL forKey:@"documentURL"];
}

- (void)dealloc
{
    [_data release];
    [_members release];
    [_manifestURL release];
    [_documentURL release];
    [_icons release];
    [super dealloc];
}

@end
