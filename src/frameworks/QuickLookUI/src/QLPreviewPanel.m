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

#import <QuickLookUI/QLPreviewPanel.h>

// A minimal Quick Look panel. There are no preview generators, so the panel
// shows the current item's title and path rather than its contents, but it
// follows the controller/data-source protocol that apps drive it with.

static QLPreviewPanel *sharedPanel = nil;

@implementation QLPreviewPanel {
    id _currentController;
    id <QLPreviewPanelDataSource> _dataSource;
    NSInteger _currentPreviewItemIndex;
    id _displayState;
    NSTextField *_label;
}

@synthesize dataSource = _dataSource;
@synthesize displayState = _displayState;

+ (QLPreviewPanel *) sharedPreviewPanel {
    if (sharedPanel == nil) {
        sharedPanel = [[QLPreviewPanel alloc]
                initWithContentRect: NSMakeRect(0, 0, 480, 320)
                          styleMask: NSTitledWindowMask | NSClosableWindowMask |
                                     NSResizableWindowMask | NSUtilityWindowMask
                            backing: NSBackingStoreBuffered
                              defer: YES];
    }
    return sharedPanel;
}

+ (BOOL) sharedPreviewPanelExists {
    return sharedPanel != nil;
}

- (instancetype) initWithContentRect: (NSRect) rect
                           styleMask: (NSWindowStyleMask) style
                             backing: (NSBackingStoreType) backing
                               defer: (BOOL) defer
{
    self = [super initWithContentRect: rect
                            styleMask: style
                              backing: backing
                                defer: defer];
    if (self == nil)
        return nil;

    [self setTitle: @"Quick Look"];
    [self setFloatingPanel: YES];
    [self setHidesOnDeactivate: NO];
    [self setReleasedWhenClosed: NO];

    _label = [[NSTextField alloc]
            initWithFrame: NSInsetRect([[self contentView] bounds], 20, 20)];
    [_label setEditable: NO];
    [_label setSelectable: YES];
    [_label setBordered: NO];
    [_label setDrawsBackground: NO];
    [_label setAlignment: NSCenterTextAlignment];
    [_label setAutoresizingMask: NSViewWidthSizable | NSViewHeightSizable];
    [_label setStringValue: @""];
    [[self contentView] addSubview: _label];
    return self;
}

- (void) dealloc {
    [_label release];
    [_displayState release];
    [super dealloc];
}

- (id) currentController {
    return _currentController;
}

- (id <QLPreviewPanelDelegate>) delegate {
    return (id <QLPreviewPanelDelegate>) [super delegate];
}

- (void) setDelegate: (id <QLPreviewPanelDelegate>) delegate {
    [super setDelegate: delegate];
}

// Walk the responder chain of the key window, then the app and its delegate,
// for the first object that accepts control of the panel.
- (id) _findController {
    NSWindow *window = [NSApp keyWindow];
    if (window == self)
        window = [NSApp mainWindow];

    NSResponder *responder = [window firstResponder];
    while (responder != nil) {
        if ([responder respondsToSelector: @selector(acceptsPreviewPanelControl:)] &&
            [responder acceptsPreviewPanelControl: self])
            return responder;
        responder = [responder nextResponder];
    }

    id delegate = [window delegate];
    if ([delegate respondsToSelector: @selector(acceptsPreviewPanelControl:)] &&
        [delegate acceptsPreviewPanelControl: self])
        return delegate;
    if ([NSApp respondsToSelector: @selector(acceptsPreviewPanelControl:)] &&
        [NSApp acceptsPreviewPanelControl: self])
        return NSApp;
    delegate = [NSApp delegate];
    if ([delegate respondsToSelector: @selector(acceptsPreviewPanelControl:)] &&
        [delegate acceptsPreviewPanelControl: self])
        return delegate;
    return nil;
}

- (void) updateController {
    id controller = [self _findController];
    if (controller == _currentController)
        return;

    if ([_currentController respondsToSelector: @selector(endPreviewPanelControl:)])
        [_currentController endPreviewPanelControl: self];
    _currentController = controller;
    if ([_currentController respondsToSelector: @selector(beginPreviewPanelControl:)])
        [_currentController beginPreviewPanelControl: self];
    [self reloadData];
}

- (NSInteger) _numberOfItems {
    if (![_dataSource respondsToSelector: @selector(numberOfPreviewItemsInPreviewPanel:)])
        return 0;
    return [_dataSource numberOfPreviewItemsInPreviewPanel: self];
}

- (id <QLPreviewItem>) currentPreviewItem {
    NSInteger count = [self _numberOfItems];
    if (_currentPreviewItemIndex < 0 || _currentPreviewItemIndex >= count)
        return nil;
    return [_dataSource previewPanel: self
                  previewItemAtIndex: _currentPreviewItemIndex];
}

- (NSInteger) currentPreviewItemIndex {
    return _currentPreviewItemIndex;
}

- (void) setCurrentPreviewItemIndex: (NSInteger) index {
    _currentPreviewItemIndex = index;
    [self refreshCurrentPreviewItem];
}

- (void) reloadData {
    NSInteger count = [self _numberOfItems];
    if (_currentPreviewItemIndex >= count)
        _currentPreviewItemIndex = count > 0 ? count - 1 : 0;
    [self refreshCurrentPreviewItem];
}

- (void) refreshCurrentPreviewItem {
    id <QLPreviewItem> item = [self currentPreviewItem];
    NSString *title = nil;
    NSURL *url = nil;

    if ([item respondsToSelector: @selector(previewItemTitle)])
        title = [item previewItemTitle];
    if ([item respondsToSelector: @selector(previewItemURL)])
        url = [item previewItemURL];
    if (title == nil)
        title = [url isFileURL] ? [[url path] lastPathComponent]
                                : [url absoluteString];

    if (item == nil) {
        [self setTitle: @"Quick Look"];
        [_label setStringValue: @"No item selected"];
    } else {
        [self setTitle: title ?: @"Quick Look"];
        NSString *where = [url isFileURL] ? [url path] : [url absoluteString];
        [_label setStringValue: [NSString stringWithFormat:
                @"%@\n\n%@\n\n(Previews are not available in Darling.)",
                title ?: @"", where ?: @""]];
    }
}

- (void) makeKeyAndOrderFront: (id) sender {
    [self updateController];
    if (![self isVisible])
        [self center];
    [super makeKeyAndOrderFront: sender];
}

- (void) orderFront: (id) sender {
    [self updateController];
    [super orderFront: sender];
}

- (void) orderOut: (id) sender {
    [super orderOut: sender];
    if ([_currentController respondsToSelector: @selector(endPreviewPanelControl:)])
        [_currentController endPreviewPanelControl: self];
    _currentController = nil;
}

- (void) close {
    [self orderOut: nil];
}

- (void) keyDown: (NSEvent *) event {
    id delegate = [self delegate];
    if ([delegate respondsToSelector: @selector(previewPanel:handleEvent:)] &&
        [delegate previewPanel: self handleEvent: event])
        return;

    NSString *chars = [event charactersIgnoringModifiers];
    if ([chars isEqualToString: @" "] || [chars isEqualToString: @"\e"]) {
        [self orderOut: nil];
        return;
    }
    [super keyDown: event];
}

- (BOOL) inFullScreenMode {
    return NO;
}

- (BOOL) isInFullScreenMode {
    return NO;
}

- (BOOL) enterFullScreenMode: (NSScreen *) screen
                 withOptions: (NSDictionary *) options
{
    return NO;
}

- (void) exitFullScreenModeWithOptions: (NSDictionary *) options {
}

@end
