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

#ifndef _QUICKLOOKUI_QLPREVIEWPANEL_H_
#define _QUICKLOOKUI_QLPREVIEWPANEL_H_

#import <AppKit/AppKit.h>
#import <QuickLookUI/QLPreviewItem.h>

@class QLPreviewPanel;

@protocol QLPreviewPanelDataSource <NSObject>
- (NSInteger) numberOfPreviewItemsInPreviewPanel: (QLPreviewPanel *) panel;
- (id <QLPreviewItem>) previewPanel: (QLPreviewPanel *) panel
                 previewItemAtIndex: (NSInteger) index;
@end

@protocol QLPreviewPanelDelegate <NSWindowDelegate>
@optional
- (BOOL) previewPanel: (QLPreviewPanel *) panel handleEvent: (NSEvent *) event;
- (NSRect) previewPanel: (QLPreviewPanel *) panel
        sourceFrameOnScreenForPreviewItem: (id <QLPreviewItem>) item;
- (id) previewPanel: (QLPreviewPanel *) panel
        transitionImageForPreviewItem: (id <QLPreviewItem>) item
                          contentRect: (NSRect *) contentRect;
@end

// Informal protocol implemented by responders that want to drive the panel.
@interface NSObject (QLPreviewPanelController)
- (BOOL) acceptsPreviewPanelControl: (QLPreviewPanel *) panel;
- (void) beginPreviewPanelControl: (QLPreviewPanel *) panel;
- (void) endPreviewPanelControl: (QLPreviewPanel *) panel;
@end

@interface QLPreviewPanel : NSPanel {
@private
    id _currentController;
    id <QLPreviewPanelDataSource> _dataSource;
    NSInteger _currentPreviewItemIndex;
    id _displayState;
    NSTextField *_label;
}

+ (QLPreviewPanel *) sharedPreviewPanel;
+ (BOOL) sharedPreviewPanelExists;

@property (readonly) id currentController;
@property (assign) id <QLPreviewPanelDataSource> dataSource;
@property (assign) id <QLPreviewPanelDelegate> delegate;
@property NSInteger currentPreviewItemIndex;
@property (readonly) id <QLPreviewItem> currentPreviewItem;
@property (retain) id displayState;
@property (readonly, getter=isInFullScreenMode) BOOL inFullScreenMode;

- (void) updateController;
- (void) reloadData;
- (void) refreshCurrentPreviewItem;
- (BOOL) enterFullScreenMode: (NSScreen *) screen withOptions: (NSDictionary *) options;
- (void) exitFullScreenModeWithOptions: (NSDictionary *) options;

@end

#endif
