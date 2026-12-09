#ifndef DARLING_WKFRAMETREENODE_H
#define DARLING_WKFRAMETREENODE_H

#import <WebKit/WKFrameInfo.h>

@interface _WKFrameTreeNode : NSObject {
    WKFrameInfo *_info;
    NSArray *_childFrames;
}
@property (readonly, copy) WKFrameInfo *info;
@property (readonly) NSArray<_WKFrameTreeNode *> *childFrames;
@end

#endif
