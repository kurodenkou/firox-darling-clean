#define _POSIX_C_SOURCE 200809L

#include "WebKitGTK.h"
#include "WebKitGTKProtocol.h"

#include <dlfcn.h>
#include <errno.h>
#include <math.h>
#include <poll.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static WebKitGTKView *view;
static unsigned long sentRevision;
static unsigned long sentHistoryRevision;
static bool outputFailed;
static uint32_t pendingNavigation;
static uint32_t activeNavigation;
static uint32_t nextPolicyTag;
static bool framePending;
static unsigned long requestedFrameRevision;

struct InlineNavigation {
    uint32_t command;
    uint32_t length;
    char payload[];
};

static struct InlineNavigation *pendingInlineNavigation;
static struct InlineNavigation *provisionalInlineNavigation;
static struct InlineNavigation *committedInlineNavigation;

struct PendingPolicy {
    struct PendingPolicy *next;
    void *decision;
    uint32_t tag;
    uint32_t navigationTag;
    char uri[];
};

static struct PendingPolicy *pendingPolicies;

static void *openLibrary(const char *name)
{
    return dlopen(name, RTLD_NOW | RTLD_LOCAL);
}

static bool transfer(int fd, void *buffer, size_t length, bool output)
{
    unsigned char *bytes = buffer;
    while (length) {
        ssize_t count = output ? write(fd, bytes, length) : read(fd, bytes, length);
        if (count < 0 && errno == EINTR)
            continue;
        if (count <= 0)
            return false;
        bytes += count;
        length -= count;
    }
    return true;
}

static bool sendPart(const void *data, size_t length)
{
    if (!outputFailed)
        outputFailed = !transfer(STDOUT_FILENO, (void *)data, length, true);
    return !outputFailed;
}

static bool sendHeader(uint32_t type, uint32_t tag, size_t length)
{
    if (length > WebKitGTKMaxMessageSize)
        return false;
    WebKitGTKMessage header = { type, length, tag };
    return sendPart(&header, sizeof(header));
}

struct PendingMessage {
    struct PendingMessage *next;
    uint32_t tag;
    void *reply;
};

static struct PendingMessage *pendingMessages;
static uint32_t nextMessageTag;

static void pageMessage(const char *name, const char *world, const char *json,
    uint32_t unusedTag, void *reply, void *data)
{
    (void)unusedTag;
    (void)data;
    struct PendingMessage *message = reply ? malloc(sizeof(*message)) : NULL;
    if (reply && !message) {
        WebKitGTKResolveMessage(reply, "Could not allocate reply", 1);
        return;
    }
    uint32_t tag = 0;
    if (message) {
        tag = ++nextMessageTag;
        if (!tag)
            tag = ++nextMessageTag;
    }
    size_t nameLength = strlen(name) + 1;
    size_t worldLength = strlen(world) + 1;
    size_t jsonLength = strlen(json) + 1;
    bool sent = sendHeader(WebKitGTKPageMessage, tag, nameLength + worldLength + jsonLength)
        && sendPart(name, nameLength) && sendPart(world, worldLength) && sendPart(json, jsonLength);
    if (message && sent) {
        *message = (struct PendingMessage){ pendingMessages, tag, reply };
        pendingMessages = message;
    } else if (message) {
        WebKitGTKResolveMessage(reply, "Could not deliver script message", 1);
        free(message);
    }
}

static void resolveMessage(uint32_t tag, const char *text, int isError)
{
    struct PendingMessage **link = &pendingMessages;
    while (*link && (*link)->tag != tag)
        link = &(*link)->next;
    if (*link) {
        struct PendingMessage *message = *link;
        *link = message->next;
        WebKitGTKResolveMessage(message->reply, text, isError);
        free(message);
    }
}

static void *pendingDialog;
static uint32_t dialogTag;

static void requestDialog(uint32_t ignored, uint32_t kind, const char *message, const char *defaultText,
    void *dialog, void *data)
{
    (void)ignored;
    (void)data;
    if (pendingDialog) {
        WebKitGTKResolveDialog(dialog, 0, "");
        return;
    }
    if (!++dialogTag)
        ++dialogTag;
    size_t messageSize = strlen(message) + 1;
    size_t defaultSize = strlen(defaultText) + 1;
    if (sendHeader(WebKitGTKDialogRequest, dialogTag, sizeof(kind) + messageSize + defaultSize)
        && sendPart(&kind, sizeof(kind)) && sendPart(message, messageSize) && sendPart(defaultText, defaultSize))
        pendingDialog = dialog;
    else
        WebKitGTKResolveDialog(dialog, 0, "");
}

struct FindRequest {
    struct FindRequest *next;
    uint32_t tag;
    uint32_t options;
    char query[];
};

static struct FindRequest *findHead;
static struct FindRequest **findTail = &findHead;
static bool finding;

static void findReply(const void *value, size_t length, void *data)
{
    (void)data;
    struct FindRequest *request = findHead;
    findHead = request->next;
    if (!findHead)
        findTail = &findHead;
    finding = false;
    if (sendHeader(WebKitGTKFindResult, request->tag, length))
        sendPart(value, length);
    free(request);
}

static void queueFind(WebKitGTKMessage header, const char *payload)
{
    size_t length = header.length - sizeof(uint32_t);
    struct FindRequest *request = malloc(sizeof(*request) + length);
    if (!request) {
        sendHeader(WebKitGTKFindResult, header.tag, 0);
        return;
    }
    request->next = NULL;
    request->tag = header.tag;
    memcpy(&request->options, payload, sizeof(request->options));
    memcpy(request->query, payload + sizeof(request->options), length);
    *findTail = request;
    findTail = &request->next;
}

static void snapshotReply(const void *png, size_t length, void *data)
{
    uint32_t tag = (uintptr_t)data;
    if (length > WebKitGTKMaxMessageSize)
        length = 0;
    if (sendHeader(WebKitGTKSnapshotResult, tag, length))
        sendPart(png, length);
}

static void itpReply(const void *text, size_t length, void *data)
{
    if (length > WebKitGTKMaxMessageSize)
        length = 0;
    if (sendHeader(WebKitGTKITPResult, (uintptr_t)data, length))
        sendPart(text, length);
}

static void subresourceDomainsReply(const void *text, size_t length, void *data)
{
    if (length > WebKitGTKMaxMessageSize)
        length = 0;
    if (sendHeader(WebKitGTKSubresourceDomainsResult, (uintptr_t)data, length))
        sendPart(text, length);
}

struct PendingScheme {
    struct PendingScheme *next;
    void *request;
    uint32_t tag;
};

static struct PendingScheme *pendingSchemes;
static uint32_t nextSchemeTag;

static void schemeRequest(void *request, const char *uri, void *data)
{
    size_t length = uri ? strlen(uri) + 1 : 0;
    struct PendingScheme *entry = malloc(sizeof(*entry));
    if (!entry || !length || !sendHeader(WebKitGTKSchemeRequest, ++nextSchemeTag, length) ||
        !sendPart(uri, length)) {
        free(entry);
        WebKitGTKFinishNativeScheme(request, NULL, NULL, 0);
        return;
    }
    *entry = (struct PendingScheme){pendingSchemes, request, nextSchemeTag};
    pendingSchemes = entry;
}

static void finishScheme(uint32_t tag, const char *mime, const void *bytes, size_t length)
{
    struct PendingScheme **location = &pendingSchemes;
    while (*location && (*location)->tag != tag)
        location = &(*location)->next;
    if (!*location)
        return;
    struct PendingScheme *entry = *location;
    *location = entry->next;
    WebKitGTKFinishNativeScheme(entry->request, mime, bytes, length);
    free(entry);
}

static void cookieReply(const void *bytes, size_t length, void *data)
{
    if (length > WebKitGTKMaxMessageSize)
        length = 0;
    if (sendHeader(WebKitGTKCookiesResult, (uintptr_t)data, length))
        sendPart(bytes, length);
}

static void scriptReply(WebKitGTKScriptStatus status, const char *text, void *data)
{
    const uint32_t messages[] = {
        [WebKitGTKScriptSucceeded] = WebKitGTKScriptResult,
        [WebKitGTKScriptFailed] = WebKitGTKScriptError,
        [WebKitGTKScriptUnsupportedResult] = WebKitGTKScriptInvalidResult,
        [WebKitGTKScriptUnavailable] = WebKitGTKScriptHostError,
    };
    uint32_t tag = (uintptr_t)data;
    size_t length = text ? strlen(text) + 1 : 0;
    if (sendHeader(messages[status], tag, length))
        sendPart(text, length);
}

static bool sendState(void)
{
    WebKitGTKPageState state = WebKitGTKGetPageState(view);
    WebKitGTKStateMessage payload = {
        .progress = state.progress,
        .loading = state.loading,
        .canGoBack = state.canGoBack,
        .canGoForward = state.canGoForward,
        .playingAudio = state.playingAudio != 0,
        .cameraCaptureState = state.cameraCaptureState,
        .microphoneCaptureState = state.microphoneCaptureState,
        .hasOnlySecureContent = state.hasOnlySecureContent != 0,
        .inFullscreen = state.inFullscreen != 0,
        .uriLength = state.uri ? strlen(state.uri) + 1 : 0,
        .titleLength = state.title ? strlen(state.title) + 1 : 0,
    };
    size_t size = sizeof(payload) + (size_t)payload.uriLength + payload.titleLength;
    return sendHeader(WebKitGTKState, 0, size) && sendPart(&payload, sizeof(payload))
        && sendPart(state.uri, payload.uriLength) && sendPart(state.title, payload.titleLength);
}

static bool sendHistory(void)
{
    unsigned long revision = WebKitGTKHistoryRevision(view);
    if (revision == sentHistoryRevision)
        return true;

    int first = 0;
    int last = 0;
    bool hasCurrent = WebKitGTKGetHistoryItem(view, 0).identifier != 0;
    if (hasCurrent) {
        while (WebKitGTKGetHistoryItem(view, first - 1).identifier)
            --first;
        while (WebKitGTKGetHistoryItem(view, last + 1).identifier)
            ++last;
    }

    WebKitGTKHistoryInfo info = { hasCurrent ? (uint32_t)(last - first + 1) : 0, (uint32_t)-first };
    size_t length = sizeof(info) + (size_t)info.count * sizeof(WebKitGTKHistoryEntry);
    for (int offset = first; hasCurrent && offset <= last; ++offset) {
        WebKitGTKHistoryItem item = WebKitGTKGetHistoryItem(view, offset);
        length += item.uri ? strlen(item.uri) + 1 : 0;
        length += item.originalURI ? strlen(item.originalURI) + 1 : 0;
        length += item.title ? strlen(item.title) + 1 : 0;
        if (length > WebKitGTKMaxMessageSize)
            return false;
    }

    if (!sendHeader(WebKitGTKHistory, 0, length) || !sendPart(&info, sizeof(info)))
        return false;
    for (int offset = first; hasCurrent && offset <= last; ++offset) {
        WebKitGTKHistoryItem item = WebKitGTKGetHistoryItem(view, offset);
        WebKitGTKHistoryEntry entry = {
            item.identifier,
            item.uri ? strlen(item.uri) + 1 : 0,
            item.originalURI ? strlen(item.originalURI) + 1 : 0,
            item.title ? strlen(item.title) + 1 : 0,
        };
        if (!sendPart(&entry, sizeof(entry)) || !sendPart(item.uri, entry.uriLength)
            || !sendPart(item.originalURI, entry.originalURILength) || !sendPart(item.title, entry.titleLength))
            return false;
    }
    sentHistoryRevision = revision;
    return true;
}

static void sendNavigation(WebKitGTKLoadEvent event, uint32_t tag, const WebKitGTKLoadError *error)
{
    uint32_t kind = event;
    const char *uri = error && error->uri ? error->uri : "";
    const char *message = error && error->message ? error->message : "";
    size_t uriLength = strlen(uri) + 1;
    size_t messageLength = strlen(message) + 1;
    size_t length = sizeof(kind) + (error ? sizeof(error->code) + uriLength + messageLength : 0);
    if (!sendState() || !sendHistory() || !sendHeader(WebKitGTKNavigationEvent, tag, length)
        || !sendPart(&kind, sizeof(kind)) || !error)
        return;

    sendPart(&error->code, sizeof(error->code));
    sendPart(uri, uriLength);
    sendPart(message, messageLength);
}

static void sendProvisionalFailure(uint32_t tag, uint32_t code, const char *message)
{
    WebKitGTKLoadError error = { code, NULL, message };
    sendNavigation(WebKitGTKLoadProvisionalFailure, tag, &error);
}

static int requestPolicy(uint32_t unusedTag, WebKitGTKPolicyInfo action, const char *uri,
    const char *detail, const char *headers, size_t headersLength, void *decision, void *data)
{
    (void)unusedTag;
    (void)data;
    size_t length = strlen(uri) + 1;
    struct PendingPolicy *policy = malloc(sizeof(*policy) + length);
    if (!policy)
        return 0;
    uint32_t tag = ++nextPolicyTag;
    if (!tag)
        tag = ++nextPolicyTag;
    const char *text = detail ? detail : "";
    size_t detailLength = strlen(text) + 1;
    if (!sendHeader(WebKitGTKPolicyRequest, tag, sizeof(action) + length + detailLength + headersLength)
        || !sendPart(&action, sizeof(action)) || !sendPart(uri, length)
        || !sendPart(text, detailLength) || !sendPart(headers, headersLength)) {
        free(policy);
        return 0;
    }
    *policy = (struct PendingPolicy){ pendingPolicies, decision, tag, pendingNavigation };
    memcpy(policy->uri, uri, length);
    pendingPolicies = policy;
    return 1;
}

static void resolvePolicy(uint32_t tag, int allow)
{
    struct PendingPolicy **link = &pendingPolicies;
    while (*link && (*link)->tag != tag)
        link = &(*link)->next;
    if (!*link)
        return;

    struct PendingPolicy *policy = *link;
    *link = policy->next;
    if (!allow && policy->navigationTag && policy->navigationTag == pendingNavigation) {
        pendingNavigation = 0;
        free(pendingInlineNavigation);
        pendingInlineNavigation = NULL;
        WebKitGTKLoadError error = { WebKitGTKLoadErrorCancelled, policy->uri, "Navigation cancelled by policy" };
        sendNavigation(WebKitGTKLoadProvisionalFailure, policy->navigationTag, &error);
    }
    WebKitGTKResolvePolicy(policy->decision, allow);
    free(policy);
}

static void loadEvent(WebKitGTKLoadEvent event, uint32_t unusedTag, const WebKitGTKLoadError *error, void *data)
{
    (void)unusedTag;
    (void)data;
    if (event == WebKitGTKLoadProcessTerminated) {
        pendingNavigation = 0;
        activeNavigation = 0;
        free(pendingInlineNavigation);
        pendingInlineNavigation = NULL;
        free(provisionalInlineNavigation);
        provisionalInlineNavigation = NULL;
        sendNavigation(event, 0, NULL);
        return;
    }
    if (event == WebKitGTKLoadStarted) {
        activeNavigation = pendingNavigation;
        pendingNavigation = 0;
        free(provisionalInlineNavigation);
        provisionalInlineNavigation = pendingInlineNavigation;
        pendingInlineNavigation = NULL;
    } else if (event == WebKitGTKLoadCommitted) {
        free(committedInlineNavigation);
        committedInlineNavigation = provisionalInlineNavigation;
        provisionalInlineNavigation = NULL;
    }
    sendNavigation(event, activeNavigation, error);
    if (event >= WebKitGTKLoadFinished) {
        activeNavigation = 0;
        free(provisionalInlineNavigation);
        provisionalInlineNavigation = NULL;
    }
}

static void prepareNavigation(uint32_t tag)
{
    if (pendingNavigation)
        sendProvisionalFailure(pendingNavigation, WebKitGTKLoadErrorCancelled, "Navigation replaced");
    pendingNavigation = tag;
    free(pendingInlineNavigation);
    pendingInlineNavigation = NULL;
}

static void prepareInlineNavigation(WebKitGTKMessage header, const char *payload)
{
    prepareNavigation(header.tag);
    struct InlineNavigation *navigation = malloc(sizeof(*navigation) + header.length);
    if (!navigation)
        return;
    navigation->command = header.type;
    navigation->length = header.length;
    memcpy(navigation->payload, payload, header.length);
    pendingInlineNavigation = navigation;
}

static void frameReady(const void *png, size_t length, void *data)
{
    (void)data;
    framePending = false;
    if (png && sendHeader(WebKitGTKFrame, 0, length) && sendPart(png, length))
        sentRevision = requestedFrameRevision;
}

static bool sendUpdate(bool includeFrame)
{
    if (!sendState() || !sendHistory())
        return false;

    unsigned long revision = WebKitGTKPaintRevision(view);
    if (includeFrame && !framePending && sentRevision != revision) {
        framePending = true;
        requestedFrameRevision = revision;
        WebKitGTKRequestFrame(view, frameReady, NULL);
    }
    return sendHeader(WebKitGTKUpdated, 0, 0);
}

static bool handleMessage(WebKitGTKMessage header, char *payload)
{
    if (!view && header.type != WebKitGTKCreateView)
        return false;

    switch (header.type) {
    case WebKitGTKCreateView:
    case WebKitGTKResizeView: {
        WebKitGTKViewport viewport;
        if (header.length < sizeof(viewport))
            return false;
        memcpy(&viewport, payload, sizeof(viewport));
        if (header.type == WebKitGTKResizeView) {
            if (header.length != sizeof(viewport))
                return false;
            WebKitGTKResize(view, viewport.width, viewport.height);
            return true;
        }
        if (view)
            return false;
        const char *cursor = payload + sizeof(viewport), *end = payload + header.length;
        const char *paths[3];
        for (size_t index = 0; index < 3; ++index) {
            const char *terminator = memchr(cursor, 0, end - cursor);
            if (!terminator || terminator - cursor >= 4096)
                return false;
            paths[index] = terminator == cursor ? NULL : cursor;
            if (paths[index] && *paths[index] != '/')
                return false;
            cursor = terminator + 1;
        }
        if (cursor != end)
            return false;
        view = WebKitGTKCreate(viewport.width, viewport.height, viewport.javaScriptEnabled,
            viewport.allowsContentJavaScript, viewport.ephemeral, paths[0], paths[1], paths[2]);
        if (!view)
            return false;
        WebKitGTKObserveLoads(view, loadEvent, NULL);
        WebKitGTKObserveMessages(view, pageMessage, NULL);
        WebKitGTKObserveDialogs(view, requestDialog, NULL);
        WebKitGTKObservePolicy(view, requestPolicy, NULL);
        return true;
    }
    case WebKitGTKLoadURL: {
        const char *uriEnd = header.length ? memchr(payload, 0, header.length) : NULL;
        if (!uriEnd || uriEnd == payload)
            return false;
        const char *headers = uriEnd + 1;
        size_t headersLength = payload + header.length - headers;
        prepareNavigation(header.tag);
        if (!WebKitGTKLoadURI(view, payload, headers, headersLength)) {
            pendingNavigation = 0;
            sendProvisionalFailure(header.tag, WebKitGTKLoadErrorUnknown, "Invalid navigation request headers");
        }
        return true;
    }
    case WebKitGTKLoadData: {
        if (!header.length)
            return false;
        const char *fields[3];
        const char *cursor = payload;
        const char *end = payload + header.length;
        for (unsigned i = 0; i < 3; ++i) {
            const char *terminator = memchr(cursor, 0, end - cursor);
            if (!terminator)
                return false;
            fields[i] = cursor == terminator ? NULL : cursor;
            cursor = terminator + 1;
        }
        prepareInlineNavigation(header, payload);
        WebKitGTKLoadBytes(view, cursor, end - cursor, fields[0], fields[1], fields[2]);
        return true;
    }
    case WebKitGTKLoadAlternateMarkup: {
        if (!header.length || payload[header.length - 1])
            return false;
        const char *end = payload + header.length;
        const char *contentEnd = memchr(payload, 0, header.length);
        if (contentEnd + 1 == end)
            return false;
        const char *failedURI = contentEnd + 1;
        const char *uriEnd = memchr(failedURI, 0, end - failedURI);
        if (uriEnd == failedURI || uriEnd + 1 == end)
            return false;
        const char *base = uriEnd + 1;
        prepareInlineNavigation(header, payload);
        WebKitGTKLoadAlternateHTML(view, payload, failedURI, *base ? base : NULL);
        return true;
    }
    case WebKitGTKLoadMarkup: {
        char *separator = memchr(payload, 0, header.length);
        if (!separator || payload[header.length - 1] || separator == payload + header.length - 1)
            return false;
        const char *baseURI = separator + 1;
        prepareInlineNavigation(header, payload);
        WebKitGTKLoadHTML(view, payload, *baseURI ? baseURI : NULL);
        return true;
    }
    case WebKitGTKEvaluateScript:
    case WebKitGTKEvaluateLegacyScript:
    case WebKitGTKCallAsyncScript: {
        const char *separator = header.length ? memchr(payload, 0, header.length) : NULL;
        if (!separator)
            return false;
        const char *source = separator + 1;
        size_t length = payload + header.length - source;
        WebKitGTKScriptMode mode = WebKitGTKScriptEvaluate;
        if (header.type == WebKitGTKEvaluateLegacyScript)
            mode = WebKitGTKScriptLegacyString;
        else if (header.type == WebKitGTKCallAsyncScript)
            mode = WebKitGTKScriptCallAsync;
        WebKitGTKEvaluate(view, source, length, *payload ? payload : NULL,
            mode, scriptReply, (void *)(uintptr_t)header.tag);
        return true;
    }
    case WebKitGTKFindRequest:
        if (header.length < sizeof(uint32_t) + 1 || payload[header.length - 1])
            return false;
        queueFind(header, payload);
        return true;
    case WebKitGTKDialogReply:
        if (header.length < 2 || payload[header.length - 1])
            return false;
        if (pendingDialog && dialogTag == header.tag) {
            void *dialog = pendingDialog;
            pendingDialog = NULL;
            WebKitGTKResolveDialog(dialog, payload[0] != 0, payload + 1);
        }
        return true;
    case WebKitGTKPageMessageReply:
        if (header.length < 2 || payload[header.length - 1])
            return false;
        resolveMessage(header.tag, payload + 1, payload[0] != 0);
        return true;
    case WebKitGTKInspectable:
        if (header.length != 1 || (unsigned char)payload[0] > 1)
            return false;
        WebKitGTKSetInspectable(view, payload[0]);
        return true;
    case WebKitGTKOpenInspector:
        if (header.length)
            return false;
        WebKitGTKShowInspector(view);
        return true;
    case WebKitGTKCloseInspector:
        if (header.length)
            return false;
        WebKitGTKHideInspector(view);
        return true;
    case WebKitGTKMediaSourceEnabled:
        if (header.length != 1 || (unsigned char)payload[0] > 1)
            return false;
        WebKitGTKSetMediaSourceEnabled(view, payload[0]);
        return true;
    case WebKitGTKFullScreenEnabled:
        if (header.length != 1 || (unsigned char)payload[0] > 1)
            return false;
        WebKitGTKSetFullScreenEnabled(view, payload[0]);
        return true;
    case WebKitGTKSpellCheckingEnabled:
        if (header.length != 1 || (unsigned char)payload[0] > 1)
            return false;
        WebKitGTKSetSpellCheckingEnabled(view, payload[0]);
        return true;
    case WebKitGTKStorageBlockingPolicy:
        if (header.length != 1 || (unsigned char)payload[0] > 2)
            return false;
        WebKitGTKSetStorageBlockingPolicy(view, payload[0]);
        return true;
    case WebKitGTKPlatformFeature:
        if (header.length < 3 || (unsigned char)payload[0] > 1 ||
            memchr(payload + 1, 0, header.length - 1) != payload + header.length - 1)
            return false;
        WebKitGTKSetPlatformFeature(view, payload + 1, payload[0]);
        return true;
    case WebKitGTKMediaDevicesEnabled:
        if (header.length != 1 || (unsigned char)payload[0] > 1)
            return false;
        WebKitGTKSetMediaDevicesEnabled(view, payload[0]);
        return true;
    case WebKitGTKJavaScriptEnabled:
        if (header.length != 1 || (unsigned char)payload[0] > 1)
            return false;
        WebKitGTKSetJavaScriptEnabled(view, payload[0]);
        return true;
    case WebKitGTKCompositingIndicators:
        if (header.length != 1 || (unsigned char)payload[0] > 1)
            return false;
        WebKitGTKSetCompositingIndicators(view, payload[0]);
        return true;
    case WebKitGTKSetITP:
        if (header.length != 1 || (unsigned char)payload[0] > 1)
            return false;
        WebKitGTKSetITPEnabled(view, payload[0]);
        return true;
    case WebKitGTKITPRequest:
        if (header.length)
            return false;
        WebKitGTKGetITPSummary(view, itpReply, (void *)(uintptr_t)header.tag);
        return true;
    case WebKitGTKSubresourceDomainsRequest:
        if (header.length)
            return false;
        WebKitGTKGetSubresourceDomains(view, subresourceDomainsReply, (void *)(uintptr_t)header.tag);
        return true;
    case WebKitGTKClearSubresourceDomainsRequest:
        if (header.length)
            return false;
        WebKitGTKClearSubresourceDomains(view);
        return true;
    case WebKitGTKRegisterScheme:
        if (!header.length || memchr(payload, 0, header.length) != payload + header.length - 1)
            return false;
        WebKitGTKRegisterNativeURLScheme(view, payload, schemeRequest, NULL);
        return true;
    case WebKitGTKSchemeReply: {
        const char *end = header.length ? memchr(payload, 0, header.length) : NULL;
        if (header.length && !end)
            return false;
        finishScheme(header.tag, end ? payload : NULL, end ? end + 1 : NULL,
            end ? header.length - (end + 1 - payload) : 0);
        return true;
    }
    case WebKitGTKSetCookieAcceptPolicy: {
        uint32_t policy;
        if (header.length != sizeof(policy))
            return false;
        memcpy(&policy, payload, sizeof(policy));
        if (policy > 2)
            return false;
        WebKitGTKSetCookiePolicy(view, policy, NULL, NULL);
        return !header.tag || sendHeader(WebKitGTKCookieAcceptPolicyApplied, header.tag, 0);
    }
    case WebKitGTKCookiesRequest:
        if (!header.length || memchr(payload, 0, header.length) != payload + header.length - 1)
            return false;
        WebKitGTKGetCookies(view, *payload ? payload : NULL, cookieReply, (void *)(uintptr_t)header.tag);
        return true;
    case WebKitGTKAudioMuted:
        if (header.length != 1 || (unsigned char)payload[0] > 1)
            return false;
        WebKitGTKSetAudioMuted(view, payload[0]);
        return true;
    case WebKitGTKStopCapture:
        if (header.length)
            return false;
        WebKitGTKStopMediaCapture(view);
        return true;
    case WebKitGTKMinimumFontSize: {
        uint32_t size;
        if (header.length != sizeof(size))
            return false;
        memcpy(&size, payload, sizeof(size));
        WebKitGTKSetMinimumFontSize(view, size);
        return true;
    }
    case WebKitGTKEditable:
        if (header.length != 1 || (unsigned char)payload[0] > 1)
            return false;
        WebKitGTKSetEditable(view, payload[0]);
        return true;
    case WebKitGTKDrawsBackground:
        if (header.length != 1 || (unsigned char)payload[0] > 1)
            return false;
        WebKitGTKSetDrawsBackground(view, payload[0]);
        return true;
    case WebKitGTKBackForwardNavigationGestures:
        if (header.length != 1 || (unsigned char)payload[0] > 1)
            return false;
        WebKitGTKSetBackForwardNavigationGestures(view, payload[0]);
        return true;
    case WebKitGTKFontFamily:
        if (header.tag > 1 || !header.length ||
            memchr(payload, 0, header.length) != payload + header.length - 1)
            return false;
        WebKitGTKSetFontFamily(view, payload, header.tag);
        return true;
    case WebKitGTKDefaultFontSize: {
        uint32_t size;
        if (header.tag > 1 || header.length != sizeof(size))
            return false;
        memcpy(&size, payload, sizeof(size));
        WebKitGTKSetDefaultFontSize(view, size, header.tag);
        return true;
    }
    case WebKitGTKCustomCharset:
        if (!header.length || memchr(payload, 0, header.length) != payload + header.length - 1)
            return false;
        return WebKitGTKSetCustomCharset(view, *payload ? payload : NULL);
    case WebKitGTKPageZoom:
    case WebKitGTKTextZoom: {
        double zoom;
        if (header.length != sizeof(zoom))
            return false;
        memcpy(&zoom, payload, sizeof(zoom));
        if (!isfinite(zoom) || zoom <= 0)
            return false;
        WebKitGTKSetZoom(view, zoom, header.type == WebKitGTKTextZoom);
        return true;
    }
    case WebKitGTKUserAgent: {
        if (header.length < 2 || payload[header.length - 1])
            return false;
        const char *separator = memchr(payload, 0, header.length);
        if (separator + 1 == payload + header.length)
            return false;
        WebKitGTKSetUserAgent(view, payload, separator + 1);
        return true;
    }
    case WebKitGTKMessageHandlers:
        WebKitGTKSetMessageHandlers(view, payload, header.length);
        return true;
    case WebKitGTKUserScripts:
        WebKitGTKSetUserScripts(view, payload, header.length);
        return true;
    case WebKitGTKSnapshotRequest: {
        WebKitGTKSnapshotOptions options;
        if (header.length != sizeof(options))
            return false;
        memcpy(&options, payload, sizeof(options));
        WebKitGTKTakeSnapshot(view, options, snapshotReply, (void *)(uintptr_t)header.tag);
        return true;
    }
    case WebKitGTKPolicyReply:
        if (header.length != 1)
            return false;
        resolvePolicy(header.tag, payload[0] != 0);
        return true;
    case WebKitGTKKeyboardInput: {
        WebKitGTKKeyEvent event;
        if (header.length != sizeof(event))
            return false;
        memcpy(&event, payload, sizeof(event));
        WebKitGTKSendKey(view, &event);
        return true;
    }
    case WebKitGTKPointerInput: {
        WebKitGTKPointerEvent event;
        if (header.length != sizeof(event))
            return false;
        memcpy(&event, payload, sizeof(event));
        WebKitGTKSendPointer(view, &event);
        return true;
    }
    case WebKitGTKStopLoad:
        WebKitGTKStop(view);
        return true;
    case WebKitGTKReloadPage:
    case WebKitGTKReloadFromOrigin:
        if (committedInlineNavigation) {
            /* GTK does not keep a reloadable history item for inline documents. */
            struct InlineNavigation *navigation = committedInlineNavigation;
            WebKitGTKMessage replay = { navigation->command, navigation->length, header.tag };
            return handleMessage(replay, navigation->payload);
        }
        if (!WebKitGTKGetPageState(view).uri) {
            sendProvisionalFailure(header.tag, WebKitGTKLoadErrorUnknown, "There is no page to reload");
            return true;
        }
        prepareNavigation(header.tag);
        WebKitGTKReload(view, header.type == WebKitGTKReloadFromOrigin);
        return true;
    case WebKitGTKGoToHistoryItem: {
        uint32_t identifier;
        if (header.length != sizeof(identifier))
            return false;
        memcpy(&identifier, payload, sizeof(identifier));
        prepareNavigation(header.tag);
        if (!WebKitGTKGoToItem(view, identifier)) {
            pendingNavigation = 0;
            sendProvisionalFailure(header.tag, WebKitGTKLoadErrorUnknown, "History item is no longer available");
        }
        return true;
    }
    case WebKitGTKBack:
        if (!WebKitGTKGetPageState(view).canGoBack) {
            sendProvisionalFailure(header.tag, WebKitGTKLoadErrorUnknown, "There is no back history");
            return true;
        }
        prepareNavigation(header.tag);
        WebKitGTKGoBack(view);
        return true;
    case WebKitGTKForward:
        if (!WebKitGTKGetPageState(view).canGoForward) {
            sendProvisionalFailure(header.tag, WebKitGTKLoadErrorUnknown, "There is no forward history");
            return true;
        }
        prepareNavigation(header.tag);
        WebKitGTKGoForward(view);
        return true;
    case WebKitGTKUpdate:
        return sendUpdate(header.tag != 0);
    default:
        return false;
    }
}

int main(void)
{
    /* The Mach-O client can pass a temporary directory in its virtual root. */
    const char *temporaryDirectory = getenv("TMPDIR");
    struct stat temporaryDirectoryStatus;
    if (temporaryDirectory && (stat(temporaryDirectory, &temporaryDirectoryStatus) < 0
            || !S_ISDIR(temporaryDirectoryStatus.st_mode)))
        unsetenv("TMPDIR");

    /* Keep a shared-memory transport available for pages that require compositing. */
    setenv("WEBKIT_DMABUF_RENDERER_FORCE_SHM", "1", 0);
    WebKitGTKLoader loader = { openLibrary, dlsym, dlclose };
    if (!WebKitGTKInitialize(&loader)) {
        fputs("Darling WebKit: could not initialize WebKitGTK 4.1\n", stderr);
        return EXIT_FAILURE;
    }

    struct pollfd input = { .fd = STDIN_FILENO, .events = POLLIN };
    while (!outputFailed) {
        WebKitGTKPumpEvents();
        if (findHead && !finding) {
            finding = true;
            WebKitGTKFind(view, findHead->query, findHead->options, findReply, NULL);
        }
        int ready = poll(&input, 1, 10);
        if (ready < 0 && errno == EINTR)
            continue;
        if (ready < 0 || (ready && !(input.revents & POLLIN)))
            break;
        if (!ready)
            continue;

        WebKitGTKMessage header;
        if (!transfer(STDIN_FILENO, &header, sizeof(header), false)
            || header.length > WebKitGTKMaxMessageSize)
            break;

        char *payload = header.length ? malloc(header.length) : NULL;
        bool handled = (!header.length || (payload
            && transfer(STDIN_FILENO, payload, header.length, false)))
            && handleMessage(header, payload);
        free(payload);
        if (!handled)
            break;
    }

    if (view) {
        if (pendingDialog)
            WebKitGTKResolveDialog(pendingDialog, 0, "");
        while (pendingMessages)
            resolveMessage(pendingMessages->tag, "Web view closed", 1);
        WebKitGTKObservePolicy(view, NULL, NULL);
        while (pendingPolicies)
            resolvePolicy(pendingPolicies->tag, 0);
        while (pendingSchemes)
            finishScheme(pendingSchemes->tag, NULL, NULL, 0);
        WebKitGTKDestroy(view);
    }
    while (findHead) {
        struct FindRequest *request = findHead;
        findHead = request->next;
        free(request);
    }
    free(pendingInlineNavigation);
    free(provisionalInlineNavigation);
    free(committedInlineNavigation);
    return EXIT_SUCCESS;
}
