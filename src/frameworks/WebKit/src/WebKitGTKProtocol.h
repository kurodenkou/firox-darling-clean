#ifndef DARLING_WEBKIT_GTK_PROTOCOL_H
#define DARLING_WEBKIT_GTK_PROTOCOL_H

#include <stdint.h>

/* The helper and client communicate over a private, local socket. */
enum WebKitGTKLoadErrorCode {
    WebKitGTKLoadErrorUnknown,
    WebKitGTKLoadErrorUnsupportedURL,
    WebKitGTKLoadErrorCancelled,
    WebKitGTKLoadErrorFileNotFound,
    WebKitGTKLoadErrorProcessTerminated,
    WebKitGTKLoadErrorPolicyInterrupted,
};

enum WebKitGTKMessageType {
    WebKitGTKCreateView = 1,
    WebKitGTKResizeView,
    WebKitGTKLoadURL,
    WebKitGTKLoadMarkup,
    WebKitGTKEvaluateScript,
    WebKitGTKStopLoad,
    WebKitGTKReloadPage,
    WebKitGTKBack,
    WebKitGTKForward,
    WebKitGTKUpdate,
    WebKitGTKState,
    WebKitGTKFrame,
    WebKitGTKScriptResult,
    WebKitGTKScriptError,
    WebKitGTKUpdated,
    WebKitGTKNavigationEvent,
    WebKitGTKEvaluateLegacyScript,
    WebKitGTKPointerInput,
    WebKitGTKKeyboardInput,
    WebKitGTKPolicyRequest,
    WebKitGTKPolicyReply,
    WebKitGTKLoadData,
    WebKitGTKSnapshotRequest,
    WebKitGTKSnapshotResult,
    WebKitGTKLoadAlternateMarkup,
    WebKitGTKHistory,
    WebKitGTKGoToHistoryItem,
    WebKitGTKUserScripts,
    WebKitGTKMessageHandlers,
    WebKitGTKPageMessage,
    WebKitGTKPageMessageReply,
    WebKitGTKUserAgent,
    WebKitGTKPageZoom,
    WebKitGTKReloadFromOrigin,
    WebKitGTKDialogRequest,
    WebKitGTKDialogReply,
    WebKitGTKFindRequest,
    WebKitGTKFindResult,
    WebKitGTKCallAsyncScript,
    WebKitGTKScriptInvalidResult,
    WebKitGTKScriptHostError,
    WebKitGTKInspectable,
    WebKitGTKOpenInspector,
    WebKitGTKTextZoom,
    WebKitGTKCustomCharset,
    WebKitGTKDrawsBackground,
    WebKitGTKEditable,
    WebKitGTKMinimumFontSize,
    WebKitGTKJavaScriptEnabled,
    WebKitGTKCloseInspector,
    WebKitGTKCompositingIndicators,
    WebKitGTKSetITP,
    WebKitGTKITPRequest,
    WebKitGTKITPResult,
    WebKitGTKCookiesRequest,
    WebKitGTKCookiesResult,
    WebKitGTKSetCookieAcceptPolicy,
    WebKitGTKCookieAcceptPolicyApplied,
    WebKitGTKRegisterScheme,
    WebKitGTKSchemeRequest,
    WebKitGTKSchemeReply,
    WebKitGTKMediaDevicesEnabled,
    WebKitGTKPlatformFeature,
    WebKitGTKStorageBlockingPolicy,
    WebKitGTKSpellCheckingEnabled,
    WebKitGTKFullScreenEnabled,
    WebKitGTKMediaSourceEnabled,
    WebKitGTKBackForwardNavigationGestures,
    WebKitGTKFontFamily,
    WebKitGTKDefaultFontSize,
    WebKitGTKSubresourceDomainsRequest,
    WebKitGTKSubresourceDomainsResult,
    WebKitGTKClearSubresourceDomainsRequest,
    WebKitGTKAudioMuted,
    WebKitGTKStopCapture,
};

enum {
    WebKitGTKShift = 1 << 0,
    WebKitGTKControl = 1 << 1,
    WebKitGTKAlt = 1 << 2,
    WebKitGTKMeta = 1 << 3,
};

enum {
    WebKitGTKPointerButton,
    WebKitGTKPointerMotion,
    WebKitGTKPointerScroll,
};

typedef struct {
    double x;
    double y;
    double deltaX;
    double deltaY;
    uint32_t kind;
    uint32_t button;
    uint32_t modifiers;
    uint32_t pressed;
    uint32_t clickCount;
    uint32_t reserved;
} WebKitGTKPointerEvent;

/* Key symbols use the GDK/X11 keysym values for non-text keys. */
typedef struct {
    uint32_t keySymbol;
    uint32_t codePoint;
    uint32_t modifiers;
    uint32_t pressed;
} WebKitGTKKeyEvent;

enum {
    WebKitGTKActionPolicy,
    WebKitGTKResponsePolicy,
};

typedef struct {
    uint64_t contentLength;
    uint32_t kind;
    uint32_t statusCode;
    uint32_t isMainFrame;
    uint32_t canShowMIMEType;
    int32_t navigationType;
    uint32_t button;
    uint32_t modifiers;
    uint32_t reserved;
} WebKitGTKPolicyInfo;

typedef struct {
    int32_t x;
    int32_t y;
    int32_t width;
    int32_t height;
    int32_t outputWidth;
    int32_t outputHeight;
    uint32_t afterUpdates;
    uint32_t transparentBackground;
} WebKitGTKSnapshotOptions;

typedef struct {
    uint32_t count;
    uint32_t currentIndex;
} WebKitGTKHistoryInfo;

typedef struct {
    uint32_t identifier;
    uint32_t uriLength;
    uint32_t originalURILength;
    uint32_t titleLength;
} WebKitGTKHistoryEntry;

typedef struct {
    uint32_t sourceLength;
    uint32_t worldLength;
    uint32_t atDocumentEnd;
    uint32_t mainFrameOnly;
    uint32_t includeLength;
    uint32_t excludeLength;
} WebKitGTKUserScriptInfo;

enum WebKitGTKDialogKind {
    WebKitGTKAlert,
    WebKitGTKConfirm,
    WebKitGTKPrompt,
    WebKitGTKBeforeUnload,
};

enum {
    WebKitGTKFindCaseInsensitive = 1 << 0,
    WebKitGTKFindBackwards = 1 << 3,
    WebKitGTKFindWrap = 1 << 4,
};

enum { WebKitGTKMaxMessageSize = 64 * 1024 * 1024 };

typedef struct {
    int64_t expires;
    uint32_t flags;
    uint32_t fieldLengths[4];
    uint32_t reserved;
} WebKitGTKCookieRecord;

enum {
    WebKitGTKCookieSecure = 1 << 0,
    WebKitGTKCookieHTTPOnly = 1 << 1,
    WebKitGTKCookieHasExpiration = 1 << 2,
};

typedef struct {
    uint32_t type;
    uint32_t length;
    uint32_t tag;
} WebKitGTKMessage;

typedef struct {
    int32_t width;
    int32_t height;
    int32_t javaScriptEnabled;
    int32_t allowsContentJavaScript;
    int32_t ephemeral;
} WebKitGTKViewport;

typedef struct {
    double progress;
    int32_t loading;
    int32_t canGoBack;
    int32_t canGoForward;
    uint32_t uriLength;
    uint32_t titleLength;
    uint32_t playingAudio;
    uint32_t cameraCaptureState;
    uint32_t microphoneCaptureState;
    uint32_t hasOnlySecureContent;
    uint32_t inFullscreen;
} WebKitGTKStateMessage;

#endif
