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

#import <WebKit/WKBackForwardList.h>

#import <WebKit/WKBackForwardListItem.h>
#include "WebKitGTKProtocol.h"
#import "WebKitFileURL.h"
#include <string.h>

@interface WKBackForwardListItem (DarlingHistory)
- (instancetype)_initWithIdentifier:(uint32_t)identifier;
- (uint32_t)_historyIdentifier;
- (void)_recordVisit;
- (void)_setURL:(NSURL *)url initialURL:(NSURL *)initialURL title:(NSString *)title;
@end

static BOOL readString(const char **cursor, const char *end, uint32_t length, NSString **value)
{
    *value = nil;
    if (!length)
        return YES;
    if (length > (size_t)(end - *cursor) || (*cursor)[length - 1])
        return NO;
    *value = [[[NSString alloc] initWithBytes:*cursor length:length - 1
        encoding:NSUTF8StringEncoding] autorelease];
    *cursor += length;
    return *value != nil;
}

@implementation WKBackForwardList

- (void)dealloc
{
    [_items release];
    [super dealloc];
}

- (WKBackForwardListItem *)itemAtIndex:(NSInteger)index
{
    NSInteger current = _currentIndex;
    if (index < -current || index >= (NSInteger)_items.count - current)
        return nil;
    return [_items objectAtIndex:current + index];
}

- (WKBackForwardListItem *)currentItem
{
    return [self itemAtIndex:0];
}

- (WKBackForwardListItem *)backItem
{
    return [self itemAtIndex:-1];
}

- (WKBackForwardListItem *)forwardItem
{
    return [self itemAtIndex:1];
}

- (NSArray *)backList
{
    return _currentIndex ? [_items subarrayWithRange:NSMakeRange(0, _currentIndex)] : @[];
}

- (NSArray *)forwardList
{
    NSUInteger start = _currentIndex + 1;
    return start < _items.count ? [_items subarrayWithRange:NSMakeRange(start, _items.count - start)] : @[];
}

- (BOOL)_containsItem:(WKBackForwardListItem *)item
{
    return _items && item && [_items indexOfObjectIdenticalTo:item] != NSNotFound;
}

- (uint32_t)_identifierForItem:(WKBackForwardListItem *)item
{
    if (item == self.currentItem || ![self _containsItem:item])
        return 0;
    return [item _historyIdentifier];
}

- (void)_replaceHistory:(const void *)bytes length:(size_t)length
{
    WebKitGTKHistoryInfo info;
    if (length < sizeof(info))
        return;
    memcpy(&info, bytes, sizeof(info));
    if ((info.count && info.currentIndex >= info.count) || (!info.count && info.currentIndex)
        || info.count > (length - sizeof(info)) / sizeof(WebKitGTKHistoryEntry))
        return;

    NSMutableDictionary *previous = [NSMutableDictionary dictionaryWithCapacity:_items.count];
    for (WKBackForwardListItem *item in _items)
        [previous setObject:item forKey:@([item _historyIdentifier])];

    const char *cursor = (const char *)bytes + sizeof(info);
    const char *end = (const char *)bytes + length;
    NSMutableArray *items = [NSMutableArray arrayWithCapacity:info.count];
    NSMutableArray *values = [NSMutableArray arrayWithCapacity:info.count];
    for (uint32_t index = 0; index < info.count; ++index) {
        WebKitGTKHistoryEntry entry;
        if ((size_t)(end - cursor) < sizeof(entry))
            return;
        memcpy(&entry, cursor, sizeof(entry));
        cursor += sizeof(entry);

        NSString *url, *initialURL, *title;
        if (!entry.identifier || !readString(&cursor, end, entry.uriLength, &url)
            || !readString(&cursor, end, entry.originalURILength, &initialURL)
            || !readString(&cursor, end, entry.titleLength, &title))
            return;
        WKBackForwardListItem *item = [previous objectForKey:@(entry.identifier)];
        if (!item)
            item = [[[WKBackForwardListItem alloc] _initWithIdentifier:entry.identifier] autorelease];
        [items addObject:item];
        [values addObject:@[url ?: @"", initialURL ?: @"", title ?: @""]];
    }
    if (cursor != end)
        return;

    for (NSUInteger index = 0; index < items.count; ++index) {
        WKBackForwardListItem *item = [items objectAtIndex:index];
        NSArray *entry = [values objectAtIndex:index];
        NSString *url = [entry objectAtIndex:0];
        NSString *initialURL = [entry objectAtIndex:1];
        NSString *title = [entry objectAtIndex:2];
        [item _setURL:url.length ? DarlingWebKitGuestURL([NSURL URLWithString:url]) : nil
            initialURL:initialURL.length ? DarlingWebKitGuestURL([NSURL URLWithString:initialURL]) : nil
            title:title.length ? title : nil];
    }
    WKBackForwardListItem *current = info.count ? [items objectAtIndex:info.currentIndex] : nil;
    if (current != self.currentItem)
        [current _recordVisit];
    [_items release];
    _items = [items copy];
    _currentIndex = info.currentIndex;
}

@end
