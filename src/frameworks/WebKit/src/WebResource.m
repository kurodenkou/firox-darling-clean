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

#import <WebKit/WebResource.h>
#import "WebResourcePrivate.h"

// Keys used by Apple's web archive property list format.
NSString * const _WebResourceDataKey = @"WebResourceData";
NSString * const _WebResourceURLKey = @"WebResourceURL";
NSString * const _WebResourceMIMETypeKey = @"WebResourceMIMEType";
NSString * const _WebResourceTextEncodingNameKey = @"WebResourceTextEncodingName";
NSString * const _WebResourceFrameNameKey = @"WebResourceFrameName";

@implementation WebResource

@synthesize data = _data;
@synthesize URL = _URL;
@synthesize MIMEType = _MIMEType;
@synthesize textEncodingName = _textEncodingName;
@synthesize frameName = _frameName;

- (instancetype) init {
    return [self initWithData: nil URL: nil MIMEType: nil
             textEncodingName: nil frameName: nil];
}

- (instancetype) initWithData: (NSData *) data
                          URL: (NSURL *) URL
                     MIMEType: (NSString *) MIMEType
             textEncodingName: (NSString *) textEncodingName
                    frameName: (NSString *) frameName
{
    self = [super init];
    if (self == nil)
        return nil;
    if (data == nil || URL == nil) {
        [self release];
        return nil;
    }
    _data = [data copy];
    _URL = [URL retain];
    _MIMEType = [MIMEType copy];
    _textEncodingName = [textEncodingName copy];
    _frameName = [frameName copy];
    return self;
}

- (instancetype) _initWithPropertyList: (NSDictionary *) plist {
    if (![plist isKindOfClass: [NSDictionary class]]) {
        [self release];
        return nil;
    }
    NSData *data = [plist objectForKey: _WebResourceDataKey];
    NSString *urlString = [plist objectForKey: _WebResourceURLKey];
    NSURL *URL = [urlString isKindOfClass: [NSString class]]
                         ? [NSURL URLWithString: urlString]
                         : nil;
    if (![data isKindOfClass: [NSData class]]) {
        // Text resources are sometimes stored as strings.
        if ([data isKindOfClass: [NSString class]])
            data = [(NSString *) data dataUsingEncoding: NSUTF8StringEncoding];
        else
            data = nil;
    }
    return [self initWithData: data
                          URL: URL
                     MIMEType: [plist objectForKey: _WebResourceMIMETypeKey]
             textEncodingName: [plist objectForKey: _WebResourceTextEncodingNameKey]
                    frameName: [plist objectForKey: _WebResourceFrameNameKey]];
}

- (NSDictionary *) _propertyListRepresentation {
    NSMutableDictionary *plist = [NSMutableDictionary dictionary];
    [plist setObject: _data forKey: _WebResourceDataKey];
    [plist setObject: [_URL absoluteString] forKey: _WebResourceURLKey];
    if (_MIMEType)
        [plist setObject: _MIMEType forKey: _WebResourceMIMETypeKey];
    if (_textEncodingName)
        [plist setObject: _textEncodingName forKey: _WebResourceTextEncodingNameKey];
    if (_frameName)
        [plist setObject: _frameName forKey: _WebResourceFrameNameKey];
    return plist;
}

- (void) dealloc {
    [_data release];
    [_URL release];
    [_MIMEType release];
    [_textEncodingName release];
    [_frameName release];
    [super dealloc];
}

- (id) copyWithZone: (NSZone *) zone {
    return [self retain]; // immutable
}

- (void) encodeWithCoder: (NSCoder *) coder {
    [coder encodeObject: _data forKey: _WebResourceDataKey];
    [coder encodeObject: _URL forKey: _WebResourceURLKey];
    [coder encodeObject: _MIMEType forKey: _WebResourceMIMETypeKey];
    [coder encodeObject: _textEncodingName forKey: _WebResourceTextEncodingNameKey];
    [coder encodeObject: _frameName forKey: _WebResourceFrameNameKey];
}

- (instancetype) initWithCoder: (NSCoder *) coder {
    return [self initWithData: [coder decodeObjectForKey: _WebResourceDataKey]
                          URL: [coder decodeObjectForKey: _WebResourceURLKey]
                     MIMEType: [coder decodeObjectForKey: _WebResourceMIMETypeKey]
             textEncodingName: [coder decodeObjectForKey: _WebResourceTextEncodingNameKey]
                    frameName: [coder decodeObjectForKey: _WebResourceFrameNameKey]];
}

- (NSString *) description {
    return [NSString stringWithFormat: @"<%@ %p: %@ (%@, %lu bytes)>",
            [self class], self, _URL, _MIMEType,
            (unsigned long) [_data length]];
}

@end
