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

#include <Foundation/Foundation.h>

#ifndef DARLING_WKAPPLICATIONMANIFEST_H
#define DARLING_WKAPPLICATIONMANIFEST_H

@interface _WKApplicationManifestIcon : NSObject <NSSecureCoding> {
    NSURL *_src;
    NSArray *_sizes;
    NSString *_type;
    NSArray *_purposes;
}
@property (readonly, copy) NSURL *src;
@property (readonly, copy) NSArray<NSString *> *sizes;
@property (readonly, copy) NSString *type;
@property (readonly) NSArray<NSNumber *> *purposes;
@end

@interface _WKApplicationManifest : NSObject <NSSecureCoding> {
    NSData *_data;
    NSDictionary *_members;
    NSURL *_manifestURL;
    NSURL *_documentURL;
    NSArray *_icons;
}
- (instancetype)initWithJSONData:(NSData *)data manifestURL:(NSURL *)manifestURL documentURL:(NSURL *)documentURL;
@property (readonly, copy) NSString *rawJSON;
@property (readonly, copy) NSString *name;
@property (readonly, copy) NSString *shortName;
@property (readonly, copy) NSString *applicationDescription;
@property (readonly, copy) NSURL *manifestURL;
@property (readonly, copy) NSURL *startURL;
@property (readonly, copy) NSArray<_WKApplicationManifestIcon *> *icons;

@end

#endif
