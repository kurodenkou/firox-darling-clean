#ifndef DARLING_WEBKIT_GTK_H
#define DARLING_WEBKIT_GTK_H

#include <stddef.h>
#include <stdint.h>
#include "WebKitGTKProtocol.h"

typedef struct WebKitGTKView WebKitGTKView;

typedef struct {
    void *(*open)(const char *);
    void *(*symbol)(void *, const char *);
    int (*close)(void *);
} WebKitGTKLoader;

typedef struct {
    const char *uri;
    const char *title;
    double progress;
    int loading;
    int canGoBack;
    int canGoForward;
    int playingAudio;
    uint32_t cameraCaptureState;
    uint32_t microphoneCaptureState;
    int hasOnlySecureContent;
    int inFullscreen;
} WebKitGTKPageState;

typedef enum {
    WebKitGTKLoadStarted,
    WebKitGTKLoadRedirected,
    WebKitGTKLoadCommitted,
    WebKitGTKLoadFinished,
    WebKitGTKLoadProvisionalFailure,
    WebKitGTKLoadFailure,
    WebKitGTKLoadProcessTerminated,
    WebKitGTKLoadDisconnected,
} WebKitGTKLoadEvent;

typedef struct {
    uint32_t code;
    const char *uri;
    const char *message;
} WebKitGTKLoadError;

typedef void (*WebKitGTKLoadObserver)(WebKitGTKLoadEvent event, uint32_t tag,
    const WebKitGTKLoadError *error, void *data);
void WebKitGTKObserveLoads(WebKitGTKView *view, WebKitGTKLoadObserver observer, void *data);
uint32_t WebKitGTKStartNavigation(WebKitGTKView *view, uint32_t command,
    const void *payload, size_t length, const void *additional, size_t additionalLength);

typedef int (*WebKitGTKPolicyObserver)(uint32_t tag, WebKitGTKPolicyInfo action,
    const char *uri, const char *detail, const char *headers, size_t headersLength,
    void *decision, void *data);
void WebKitGTKObservePolicy(WebKitGTKView *view, WebKitGTKPolicyObserver observer, void *data);
void WebKitGTKResolvePolicy(void *decision, int allow);
void WebKitGTKReplyPolicy(WebKitGTKView *view, uint32_t tag, int allow);

/* Call from the UI thread. Page state strings are borrowed from the view. */
int WebKitGTKInitialize(const WebKitGTKLoader *loader);
WebKitGTKView *WebKitGTKCreate(int width, int height, int javaScriptEnabled, int allowsContentJavaScript,
    int ephemeral, const char *dataDirectory, const char *cacheDirectory, const char *hstsDirectory);
void WebKitGTKDestroy(WebKitGTKView *view);
void WebKitGTKResize(WebKitGTKView *view, int width, int height);
void WebKitGTKPumpEvents(void);
void WebKitGTKPoll(WebKitGTKView *view, int includeFrame);
int WebKitGTKLoadURI(WebKitGTKView *view, const char *uri, const char *headers, size_t length);
void WebKitGTKLoadBytes(WebKitGTKView *view, const void *bytes, size_t length,
    const char *mimeType, const char *encoding, const char *baseURI);
void WebKitGTKLoadAlternateHTML(WebKitGTKView *view, const char *html,
    const char *unreachableURI, const char *baseURI);
void WebKitGTKLoadHTML(WebKitGTKView *view, const char *html, const char *baseURI);
typedef enum {
    WebKitGTKScriptSucceeded,
    WebKitGTKScriptFailed,
    WebKitGTKScriptUnsupportedResult,
    WebKitGTKScriptUnavailable,
} WebKitGTKScriptStatus;
typedef void (*WebKitGTKScriptReply)(WebKitGTKScriptStatus status, const char *text, void *data);
typedef enum {
    WebKitGTKScriptEvaluate,
    WebKitGTKScriptLegacyString,
    WebKitGTKScriptCallAsync,
} WebKitGTKScriptMode;

void WebKitGTKEvaluate(WebKitGTKView *view, const char *script, size_t length,
    const char *world, WebKitGTKScriptMode mode, WebKitGTKScriptReply reply, void *data);
typedef void (*WebKitGTKMessageObserver)(const char *name, const char *world, const char *json, uint32_t tag, void *reply, void *data);
typedef void (*WebKitGTKDialogObserver)(uint32_t tag, uint32_t kind, const char *message,
    const char *defaultText, void *dialog, void *data);
void WebKitGTKObserveDialogs(WebKitGTKView *view, WebKitGTKDialogObserver observer, void *data);
void WebKitGTKResolveDialog(void *dialog, int accepted, const char *text);
void WebKitGTKReplyToDialog(WebKitGTKView *view, uint32_t tag, int accepted, const char *text);
void WebKitGTKObserveMessages(WebKitGTKView *view, WebKitGTKMessageObserver observer, void *data);
void WebKitGTKResolveMessage(void *reply, const char *text, int isError);
void WebKitGTKReplyToMessage(WebKitGTKView *view, uint32_t tag, const char *text, int isError);
void WebKitGTKSetMessageHandlers(WebKitGTKView *view, const void *records, size_t length);
int WebKitGTKSetCustomCharset(WebKitGTKView *view, const char *charset);
void WebKitGTKSetJavaScriptEnabled(WebKitGTKView *view, int enabled);
void WebKitGTKSetSpellCheckingEnabled(WebKitGTKView *view, int enabled);
void WebKitGTKSetStorageBlockingPolicy(WebKitGTKView *view, unsigned policy);
void WebKitGTKSetPlatformFeature(WebKitGTKView *view, const char *identifier, int enabled);
void WebKitGTKSetFontFamily(WebKitGTKView *view, const char *family, int fixedPitch);
void WebKitGTKSetDefaultFontSize(WebKitGTKView *view, uint32_t size, int fixedPitch);
void WebKitGTKSetMediaDevicesEnabled(WebKitGTKView *view, int enabled);
void WebKitGTKSetFullScreenEnabled(WebKitGTKView *view, int enabled);
void WebKitGTKSetMediaSourceEnabled(WebKitGTKView *view, int enabled);
void WebKitGTKSetCompositingIndicators(WebKitGTKView *view, int enabled);
void WebKitGTKSetITPEnabled(WebKitGTKView *view, int enabled);
void WebKitGTKSetAudioMuted(WebKitGTKView *view, int muted);
void WebKitGTKStopMediaCapture(WebKitGTKView *view);
void WebKitGTKSetMinimumFontSize(WebKitGTKView *view, uint32_t size);
void WebKitGTKSetEditable(WebKitGTKView *view, int editable);
void WebKitGTKSetDrawsBackground(WebKitGTKView *view, int drawsBackground);
void WebKitGTKSetBackForwardNavigationGestures(WebKitGTKView *view, int enabled);
void WebKitGTKSetZoom(WebKitGTKView *view, double zoom, int textOnly);
void WebKitGTKSetInspectable(WebKitGTKView *view, int inspectable);
void WebKitGTKShowInspector(WebKitGTKView *view);
void WebKitGTKHideInspector(WebKitGTKView *view);
void WebKitGTKSetUserAgent(WebKitGTKView *view, const char *custom, const char *applicationName);
void WebKitGTKSetUserScripts(WebKitGTKView *view, const void *records, size_t length);
void WebKitGTKSendKey(WebKitGTKView *view, const WebKitGTKKeyEvent *event);
void WebKitGTKSendPointer(WebKitGTKView *view, const WebKitGTKPointerEvent *event);
typedef void (*WebKitGTKSchemeObserver)(uint32_t tag, const char *uri, void *data);
void WebKitGTKObserveSchemes(WebKitGTKView *view, WebKitGTKSchemeObserver observer, void *data);
void WebKitGTKRegisterURLScheme(WebKitGTKView *view, const char *scheme);
void WebKitGTKReplyToScheme(WebKitGTKView *view, uint32_t tag, const char *mime, const void *bytes, size_t length);
typedef void (*WebKitGTKNativeSchemeHandler)(void *request, const char *uri, void *data);
void WebKitGTKRegisterNativeURLScheme(WebKitGTKView *view, const char *scheme, WebKitGTKNativeSchemeHandler handler, void *data);
void WebKitGTKFinishNativeScheme(void *request, const char *mime, const void *bytes, size_t length);
void WebKitGTKStop(WebKitGTKView *view);
void WebKitGTKReload(WebKitGTKView *view, int bypassCache);
void WebKitGTKGoBack(WebKitGTKView *view);
typedef struct {
    uint32_t identifier;
    const char *uri;
    const char *originalURI;
    const char *title;
} WebKitGTKHistoryItem;

unsigned long WebKitGTKHistoryRevision(WebKitGTKView *view);
WebKitGTKHistoryItem WebKitGTKGetHistoryItem(WebKitGTKView *view, int offset);
int WebKitGTKGoToItem(WebKitGTKView *view, uint32_t identifier);
typedef void (*WebKitGTKHistoryObserver)(const void *bytes, size_t length, void *data);
void WebKitGTKObserveHistory(WebKitGTKView *view, WebKitGTKHistoryObserver observer, void *data);
void WebKitGTKGoForward(WebKitGTKView *view);
typedef void (*WebKitGTKStateObserver)(WebKitGTKPageState state, void *data);
void WebKitGTKObserveState(WebKitGTKView *view, WebKitGTKStateObserver observer, void *data);
WebKitGTKPageState WebKitGTKGetPageState(WebKitGTKView *view);
unsigned long WebKitGTKPaintRevision(WebKitGTKView *view);
typedef void (*WebKitGTKBinaryReply)(const void *png, size_t length, void *data);
void WebKitGTKSetCookiePolicy(WebKitGTKView *view, uint32_t policy, WebKitGTKBinaryReply reply, void *data);
void WebKitGTKGetCookies(WebKitGTKView *view, const char *uri, WebKitGTKBinaryReply reply, void *data);
void WebKitGTKGetITPSummary(WebKitGTKView *view, WebKitGTKBinaryReply reply, void *data);
void WebKitGTKGetSubresourceDomains(WebKitGTKView *view, WebKitGTKBinaryReply reply, void *data);
void WebKitGTKClearSubresourceDomains(WebKitGTKView *view);
void WebKitGTKSetCookiePolicy(WebKitGTKView *view, uint32_t policy, WebKitGTKBinaryReply reply, void *data);
void WebKitGTKGetCookies(WebKitGTKView *view, const char *uri, WebKitGTKBinaryReply reply, void *data);
void WebKitGTKGetITPSummary(WebKitGTKView *view, WebKitGTKBinaryReply reply, void *data);
void WebKitGTKTakeSnapshot(WebKitGTKView *view, WebKitGTKSnapshotOptions options,
    WebKitGTKBinaryReply reply, void *data);
void WebKitGTKFind(WebKitGTKView *view, const char *query, uint32_t options,
    WebKitGTKBinaryReply reply, void *data);
void WebKitGTKRequestFrame(WebKitGTKView *view, WebKitGTKBinaryReply reply, void *data);
/* Release a successful snapshot with WebKitGTKFree. */
unsigned char *WebKitGTKCopyPNG(WebKitGTKView *view, size_t *length);
void WebKitGTKFree(void *buffer);

#endif
