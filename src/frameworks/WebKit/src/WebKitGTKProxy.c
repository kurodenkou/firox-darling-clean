#include "WebKitGTK.h"
#include "WebKitGTKProtocol.h"

#include <dispatch/dispatch.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdbool.h>
#include <spawn.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

#ifndef DARLING_WEBKIT_HOST_PATH
#define DARLING_WEBKIT_HOST_PATH "/usr/libexec/darling/darling-webkit-gtk"
#endif

extern char **environ;

struct Evaluation {
    struct Evaluation *next;
    WebKitGTKScriptReply reply;
    void *data;
    uint32_t tag;
};

struct BinaryRequest {
    struct BinaryRequest *next;
    WebKitGTKBinaryReply reply;
    void *data;
    uint32_t tag;
};

struct WebKitGTKView {
    int socket;
    pid_t child;
    unsigned char *outgoing;
    size_t outgoingLength;
    size_t outgoingOffset;
    WebKitGTKMessage incomingHeader;
    size_t incomingOffset;
    unsigned char *incoming;
    WebKitGTKPageState state;
    char *stateStrings;
    unsigned char *frame;
    size_t frameLength;
    unsigned long paintRevision;
    bool updatePending;
    uint32_t nextTag;
    struct Evaluation *evaluations;
    struct BinaryRequest *binaryRequests;
    WebKitGTKLoadObserver loadObserver;
    WebKitGTKStateObserver stateObserver;
    void *stateObserverData;
    WebKitGTKHistoryObserver historyObserver;
    WebKitGTKMessageObserver messageObserver;
    WebKitGTKDialogObserver dialogObserver;
    WebKitGTKSchemeObserver schemeObserver;
    void *schemeObserverData;
    void *dialogObserverData;
    void *messageObserverData;
    void *historyObserverData;
    WebKitGTKPolicyObserver policyObserver;
    void *policyObserverData;
    void *loadObserverData;
};

static void publishState(WebKitGTKView *view)
{
    if (view->stateObserver)
        view->stateObserver(view->state, view->stateObserverData);
}

static void disconnect(WebKitGTKView *view)
{
    if (view->socket != -1) {
        close(view->socket);
        view->socket = -1;
        if (view->state.loading) {
            view->state.loading = 0;
            publishState(view);
        }
        if (view->loadObserver) {
            WebKitGTKLoadError error = { WebKitGTKLoadErrorUnknown, NULL, "Darling WebKit host disconnected" };
            view->loadObserver(WebKitGTKLoadDisconnected, 0, &error, view->loadObserverData);
        }
    }
    if (view->child > 0 && waitpid(view->child, NULL, WNOHANG) == view->child)
        view->child = 0;
    while (view->binaryRequests) {
        struct BinaryRequest *snapshot = view->binaryRequests;
        view->binaryRequests = snapshot->next;
        snapshot->reply(NULL, 0, snapshot->data);
        free(snapshot);
    }
    while (view->evaluations) {
        struct Evaluation *evaluation = view->evaluations;
        view->evaluations = evaluation->next;
        evaluation->reply(WebKitGTKScriptUnavailable, "Darling WebKit host disconnected", evaluation->data);
        free(evaluation);
    }
}

static bool queueMessage(WebKitGTKView *view, uint32_t type, uint32_t tag,
    const void *first, size_t firstLength, const void *second, size_t secondLength)
{
    if (view->socket == -1 || firstLength > WebKitGTKMaxMessageSize
        || secondLength > WebKitGTKMaxMessageSize - firstLength)
        return false;

    size_t payloadLength = firstLength + secondLength;
    size_t queued = view->outgoingLength - view->outgoingOffset;
    size_t total = queued + sizeof(WebKitGTKMessage) + payloadLength;
    if (total > WebKitGTKMaxMessageSize + sizeof(WebKitGTKMessage))
        return false;

    if (queued)
        memmove(view->outgoing, view->outgoing + view->outgoingOffset, queued);
    view->outgoingLength = queued;
    view->outgoingOffset = 0;

    unsigned char *bytes = realloc(view->outgoing, total);
    if (!bytes)
        return false;
    view->outgoing = bytes;
    view->outgoingLength = total;

    WebKitGTKMessage header = { type, payloadLength, tag };
    memcpy(bytes + queued, &header, sizeof(header));
    if (firstLength)
        memcpy(bytes + queued + sizeof(header), first, firstLength);
    if (secondLength)
        memcpy(bytes + queued + sizeof(header) + firstLength, second, secondLength);
    return true;
}

static int spawnHost(pid_t *pid)
{
    int sockets[2];
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) < 0)
        return -1;

    int childSocket = fcntl(sockets[1], F_DUPFD_CLOEXEC, STDERR_FILENO + 1);
    close(sockets[1]);
    if (childSocket < 0)
        goto fail;
    if (fcntl(sockets[0], F_SETFD, FD_CLOEXEC) < 0
        || fcntl(sockets[0], F_SETFL, O_NONBLOCK) < 0)
        goto fail;
#if !defined(__arm64__)
    int enabled = 1;
    if (setsockopt(sockets[0], SOL_SOCKET, SO_NOSIGPIPE, &enabled, sizeof(enabled)) < 0)
        goto fail;
#endif

    posix_spawn_file_actions_t actions;
    if (posix_spawn_file_actions_init(&actions))
        goto fail;
    char *arguments[] = { DARLING_WEBKIT_HOST_PATH, NULL };
    int error = posix_spawn_file_actions_addclose(&actions, sockets[0])
        || posix_spawn_file_actions_adddup2(&actions, childSocket, STDIN_FILENO)
        || posix_spawn_file_actions_adddup2(&actions, childSocket, STDOUT_FILENO)
        || posix_spawn_file_actions_addclose(&actions, childSocket)
        || posix_spawn(pid, arguments[0], &actions, NULL, arguments, environ);
    posix_spawn_file_actions_destroy(&actions);
    if (error)
        goto fail;
    close(childSocket);
    return sockets[0];

fail:
    if (childSocket >= 0)
        close(childSocket);
    close(sockets[0]);
    return -1;
}

WebKitGTKView *WebKitGTKCreate(int width, int height, int javaScriptEnabled, int allowsContentJavaScript,
    int ephemeral, const char *dataDirectory, const char *cacheDirectory, const char *hstsDirectory)
{
    const char *paths[] = {dataDirectory, cacheDirectory, hstsDirectory};
    char pathBuffer[3 * 4096];
    size_t pathLength = 0;
    for (size_t index = 0; index < 3; ++index) {
        const char *path = paths[index] ? paths[index] : "";
        size_t length = strlen(path) + 1;
        if (length > 4096)
            return NULL;
        memcpy(pathBuffer + pathLength, path, length);
        pathLength += length;
    }
    WebKitGTKView *view = calloc(1, sizeof(*view));
    if (!view)
        return NULL;
    view->socket = spawnHost(&view->child);
    WebKitGTKViewport viewport = { width, height, javaScriptEnabled, allowsContentJavaScript, ephemeral };
    if (!queueMessage(view, WebKitGTKCreateView, 0, &viewport, sizeof(viewport), pathBuffer, pathLength)) {
        WebKitGTKDestroy(view);
        return NULL;
    }
    return view;
}

static void reapHost(void *data)
{
    pid_t child = (pid_t)(intptr_t)data;
    for (unsigned i = 0; i < 20; ++i) {
        pid_t result = waitpid(child, NULL, WNOHANG);
        if (result == child || (result < 0 && errno != EINTR))
            return;
        usleep(50000);
    }
    kill(child, SIGKILL);
    while (waitpid(child, NULL, 0) < 0 && errno == EINTR) {}
}

void WebKitGTKDestroy(WebKitGTKView *view)
{
    view->loadObserver = NULL;
    view->stateObserver = NULL;
    disconnect(view);
    if (view->child > 0)
        dispatch_async_f(dispatch_get_global_queue(DISPATCH_QUEUE_PRIORITY_DEFAULT, 0),
            (void *)(intptr_t)view->child, reapHost);
    free(view->incoming);
    free(view->outgoing);
    free(view->stateStrings);
    free(view->frame);
    free(view);
}

void WebKitGTKResize(WebKitGTKView *view, int width, int height)
{
    WebKitGTKViewport viewport = { .width = width, .height = height };
    queueMessage(view, WebKitGTKResizeView, 0, &viewport, sizeof(viewport), NULL, 0);
}

static bool updateState(WebKitGTKView *view, const unsigned char *payload, size_t length)
{
    if (length < sizeof(WebKitGTKStateMessage))
        return false;
    WebKitGTKStateMessage state;
    memcpy(&state, payload, sizeof(state));
    size_t stringLength = length - sizeof(state);
    if (state.uriLength > stringLength || state.titleLength != stringLength - state.uriLength)
        return false;

    const char *source = (const char *)payload + sizeof(state);
    if ((state.uriLength && source[state.uriLength - 1])
        || (state.titleLength && source[stringLength - 1]))
        return false;
    const char *previousURI = view->state.uri;
    const char *previousTitle = view->state.title;
    if (state.progress == view->state.progress && state.loading == view->state.loading
        && state.canGoBack == view->state.canGoBack && state.canGoForward == view->state.canGoForward
        && (state.playingAudio != 0) == view->state.playingAudio
        && state.cameraCaptureState == view->state.cameraCaptureState
        && state.microphoneCaptureState == view->state.microphoneCaptureState
        && (state.hasOnlySecureContent != 0) == view->state.hasOnlySecureContent
        && (state.inFullscreen != 0) == view->state.inFullscreen
        && (state.uriLength ? previousURI && !strcmp(source, previousURI) : !previousURI)
        && (state.titleLength ? previousTitle && !strcmp(source + state.uriLength, previousTitle) : !previousTitle))
        return true;

    char *strings = stringLength ? malloc(stringLength) : NULL;
    if (stringLength && !strings)
        return false;
    if (stringLength)
        memcpy(strings, source, stringLength);

    free(view->stateStrings);
    view->stateStrings = strings;
    view->state = (WebKitGTKPageState){
        .uri = state.uriLength ? strings : NULL,
        .title = state.titleLength ? strings + state.uriLength : NULL,
        .progress = state.progress,
        .loading = state.loading,
        .canGoBack = state.canGoBack,
        .canGoForward = state.canGoForward,
        .playingAudio = state.playingAudio != 0,
        .cameraCaptureState = state.cameraCaptureState,
        .microphoneCaptureState = state.microphoneCaptureState,
        .hasOnlySecureContent = state.hasOnlySecureContent != 0,
        .inFullscreen = state.inFullscreen != 0,
    };
    publishState(view);
    return true;
}

static bool handleMessage(WebKitGTKView *view)
{
    WebKitGTKMessage header = view->incomingHeader;
    switch (header.type) {
    case WebKitGTKPolicyRequest: {
        WebKitGTKPolicyInfo action;
        if (header.length <= sizeof(action) || view->incoming[header.length - 1])
            return false;
        memcpy(&action, view->incoming, sizeof(action));
        const char *uri = (const char *)view->incoming + sizeof(action);
        const char *separator = memchr(uri, 0, header.length - sizeof(action));
        if (!separator || separator == (const char *)view->incoming + header.length - 1
            || action.kind > WebKitGTKResponsePolicy)
            return false;
        const char *end = (const char *)view->incoming + header.length;
        const char *detail = separator + 1;
        const char *headers = memchr(detail, 0, end - detail);
        if (!headers)
            return false;
        ++headers;
        if (!view->policyObserver || !view->policyObserver(header.tag, action, uri, detail,
            headers, end - headers, NULL, view->policyObserverData))
            WebKitGTKReplyPolicy(view, header.tag, 1);
        return true;
    }
    case WebKitGTKNavigationEvent: {
        uint32_t event;
        if (header.length < sizeof(event))
            return false;
        memcpy(&event, view->incoming, sizeof(event));
        if (event > WebKitGTKLoadProcessTerminated)
            return false;
        WebKitGTKLoadError error;
        bool hasError = event == WebKitGTKLoadProvisionalFailure || event == WebKitGTKLoadFailure;
        if (hasError) {
            if (header.length < sizeof(event) + sizeof(error.code) + 2)
                return false;
            memcpy(&error.code, view->incoming + sizeof(event), sizeof(error.code));
            const char *end = (const char *)view->incoming + header.length;
            error.uri = (const char *)view->incoming + sizeof(event) + sizeof(error.code);
            const char *separator = memchr(error.uri, 0, end - error.uri);
            if (!separator || separator == end - 1)
                return false;
            error.message = separator + 1;
            if (memchr(error.message, 0, end - error.message) != end - 1)
                return false;
        } else if (header.length != sizeof(event)) {
            return false;
        }
        if (view->loadObserver)
            view->loadObserver(event, header.tag, hasError ? &error : NULL, view->loadObserverData);
        return true;
    }
    case WebKitGTKDialogRequest: {
        uint32_t kind;
        if (header.length < sizeof(kind) + 2 || view->incoming[header.length - 1])
            return false;
        memcpy(&kind, view->incoming, sizeof(kind));
        const char *message = (const char *)view->incoming + sizeof(kind);
        const char *separator = memchr(message, 0, header.length - sizeof(kind));
        if (separator == (const char *)view->incoming + header.length - 1)
            return false;
        if (view->dialogObserver)
            view->dialogObserver(header.tag, kind, message, separator + 1, NULL, view->dialogObserverData);
        else
            WebKitGTKReplyToDialog(view, header.tag, kind == WebKitGTKBeforeUnload, "");
        return true;
    }
    case WebKitGTKPageMessage: {
        if (header.length < 3 || view->incoming[header.length - 1])
            return false;
        const char *name = (const char *)view->incoming;
        const char *end = name + header.length;
        const char *separator = memchr(name, 0, header.length);
        if (separator == name || separator + 1 >= end)
            return false;
        const char *world = separator + 1;
        const char *worldEnd = memchr(world, 0, end - world);
        if (!worldEnd || worldEnd + 1 == end)
            return false;
        if (view->messageObserver)
            view->messageObserver(name, world, worldEnd + 1, header.tag, NULL, view->messageObserverData);
        return true;
    }
    case WebKitGTKHistory:
        if (view->historyObserver)
            view->historyObserver(view->incoming, header.length, view->historyObserverData);
        return true;
    case WebKitGTKState:
        return updateState(view, view->incoming, header.length);
    case WebKitGTKFrame:
        if (!header.length)
            return false;
        free(view->frame);
        view->frame = view->incoming;
        view->incoming = NULL;
        view->frameLength = header.length;
        ++view->paintRevision;
        return true;
    case WebKitGTKUpdated:
        view->updatePending = false;
        return true;
    case WebKitGTKSchemeRequest:
        if (!header.length || memchr(view->incoming, 0, header.length) != view->incoming + header.length - 1)
            return false;
        if (view->schemeObserver)
            view->schemeObserver(header.tag, (const char *)view->incoming, view->schemeObserverData);
        else
            WebKitGTKReplyToScheme(view, header.tag, NULL, NULL, 0);
        return true;
    case WebKitGTKSubresourceDomainsResult:
    case WebKitGTKFindResult:
    case WebKitGTKITPResult:
    case WebKitGTKCookieAcceptPolicyApplied:
    case WebKitGTKCookiesResult:
    case WebKitGTKSnapshotResult: {
        struct BinaryRequest **link = &view->binaryRequests;
        while (*link && (*link)->tag != header.tag)
            link = &(*link)->next;
        if (!*link)
            return false;
        struct BinaryRequest *snapshot = *link;
        *link = snapshot->next;
        snapshot->reply(view->incoming, header.length, snapshot->data);
        free(snapshot);
        return true;
    }
    case WebKitGTKScriptResult:
    case WebKitGTKScriptError:
    case WebKitGTKScriptInvalidResult:
    case WebKitGTKScriptHostError: {
        if (header.length && view->incoming[header.length - 1])
            return false;
        struct Evaluation **link = &view->evaluations;
        while (*link && (*link)->tag != header.tag)
            link = &(*link)->next;
        if (!*link)
            return false;
        struct Evaluation *evaluation = *link;
        *link = evaluation->next;
        WebKitGTKScriptStatus status = WebKitGTKScriptSucceeded;
        if (header.type == WebKitGTKScriptError)
            status = WebKitGTKScriptFailed;
        else if (header.type == WebKitGTKScriptInvalidResult)
            status = WebKitGTKScriptUnsupportedResult;
        else if (header.type == WebKitGTKScriptHostError)
            status = WebKitGTKScriptUnavailable;
        evaluation->reply(status, (const char *)view->incoming, evaluation->data);
        free(evaluation);
        return true;
    }
    default:
        return false;
    }
}

void WebKitGTKPoll(WebKitGTKView *view, int includeFrame)
{
    if (view->socket == -1)
        return;

    if (!view->updatePending)
        view->updatePending = queueMessage(view, WebKitGTKUpdate, includeFrame != 0, NULL, 0, NULL, 0);

    size_t writeBudget = 256 * 1024;
    while (writeBudget && view->outgoingOffset < view->outgoingLength) {
        size_t remaining = view->outgoingLength - view->outgoingOffset;
#if defined(__arm64__)
        ssize_t count = send(view->socket, view->outgoing + view->outgoingOffset,
            remaining < writeBudget ? remaining : writeBudget, MSG_NOSIGNAL);
#else
        ssize_t count = write(view->socket, view->outgoing + view->outgoingOffset,
            remaining < writeBudget ? remaining : writeBudget);
#endif
        if (count < 0 && errno == EINTR)
            continue;
        if (count < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
            break;
        if (count <= 0) {
            disconnect(view);
            return;
        }
        writeBudget -= count;
        view->outgoingOffset += count;
    }

    if (view->outgoingOffset == view->outgoingLength) {
        free(view->outgoing);
        view->outgoing = NULL;
        view->outgoingLength = 0;
        view->outgoingOffset = 0;
    }

    /* Bound each pass so large frames can't starve AppKit work. */
    size_t budget = 256 * 1024;
    while (budget) {
        size_t offset = view->incomingOffset;
        size_t headerSize = sizeof(view->incomingHeader);
        bool readingHeader = offset < headerSize;
        size_t remaining = readingHeader ? headerSize - offset
            : view->incomingHeader.length - (offset - headerSize);
        if (remaining) {
            unsigned char *destination = readingHeader
                ? (unsigned char *)&view->incomingHeader + offset
                : view->incoming + (offset - headerSize);
            ssize_t count = read(view->socket, destination, remaining < budget ? remaining : budget);
            if (count < 0 && errno == EINTR)
                continue;
            if (count < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
                return;
            if (count <= 0)
                break;
            budget -= count;
            view->incomingOffset += count;
        }
        if (readingHeader && view->incomingOffset == headerSize && view->incomingHeader.length) {
            if (view->incomingHeader.length > WebKitGTKMaxMessageSize)
                break;
            view->incoming = malloc(view->incomingHeader.length);
            if (!view->incoming)
                break;
        }
        if (view->incomingOffset == headerSize + view->incomingHeader.length) {
            if (!handleMessage(view))
                break;
            free(view->incoming);
            view->incoming = NULL;
            view->incomingOffset = 0;
        }
    }
    if (budget)
        disconnect(view);
}

void WebKitGTKObservePolicy(WebKitGTKView *view, WebKitGTKPolicyObserver observer, void *data)
{
    view->policyObserver = observer;
    view->policyObserverData = data;
}

void WebKitGTKReplyPolicy(WebKitGTKView *view, uint32_t tag, int allow)
{
    unsigned char decision = allow != 0;
    if (!queueMessage(view, WebKitGTKPolicyReply, tag, &decision, sizeof(decision), NULL, 0))
        disconnect(view);
}

void WebKitGTKObserveHistory(WebKitGTKView *view, WebKitGTKHistoryObserver observer, void *data)
{
    view->historyObserver = observer;
    view->historyObserverData = data;
}

void WebKitGTKObserveLoads(WebKitGTKView *view, WebKitGTKLoadObserver observer, void *data)
{
    view->loadObserver = observer;
    view->loadObserverData = data;
}

uint32_t WebKitGTKStartNavigation(WebKitGTKView *view, uint32_t command,
    const void *payload, size_t length, const void *additional, size_t additionalLength)
{
    uint32_t tag = ++view->nextTag;
    if (!tag)
        tag = ++view->nextTag;
    if (!queueMessage(view, command, tag, payload, length, additional, additionalLength))
        return 0;
    if (!view->state.loading) {
        view->state.loading = 1;
        publishState(view);
    }
    return tag;
}

void WebKitGTKEvaluate(WebKitGTKView *view, const char *script, size_t length,
    const char *world, WebKitGTKScriptMode mode, WebKitGTKScriptReply reply, void *data)
{
    struct Evaluation *evaluation = malloc(sizeof(*evaluation));
    uint32_t tag = ++view->nextTag;
    const uint32_t commands[] = {
        [WebKitGTKScriptEvaluate] = WebKitGTKEvaluateScript,
        [WebKitGTKScriptLegacyString] = WebKitGTKEvaluateLegacyScript,
        [WebKitGTKScriptCallAsync] = WebKitGTKCallAsyncScript,
    };
    const char *name = world ? world : "";
    if (!evaluation || !queueMessage(view, commands[mode], tag, name, strlen(name) + 1, script, length)) {
        free(evaluation);
        reply(WebKitGTKScriptUnavailable, "Unable to send JavaScript request to Darling WebKit host", data);
        return;
    }
    *evaluation = (struct Evaluation){ view->evaluations, reply, data, tag };
    view->evaluations = evaluation;
}

void WebKitGTKObserveSchemes(WebKitGTKView *view, WebKitGTKSchemeObserver observer, void *data)
{
    view->schemeObserver = observer;
    view->schemeObserverData = data;
}

void WebKitGTKRegisterURLScheme(WebKitGTKView *view, const char *scheme)
{
    queueMessage(view, WebKitGTKRegisterScheme, 0, scheme, strlen(scheme) + 1, NULL, 0);
}

void WebKitGTKReplyToScheme(WebKitGTKView *view, uint32_t tag, const char *mime, const void *bytes, size_t length)
{
    size_t mimeLength = mime ? strlen(mime) + 1 : 0;
    if (!mimeLength || mimeLength > WebKitGTKMaxMessageSize || length > WebKitGTKMaxMessageSize - mimeLength)
        queueMessage(view, WebKitGTKSchemeReply, tag, NULL, 0, NULL, 0);
    else
        queueMessage(view, WebKitGTKSchemeReply, tag, mime, mimeLength, bytes, length);
}

void WebKitGTKObserveDialogs(WebKitGTKView *view, WebKitGTKDialogObserver observer, void *data)
{
    view->dialogObserver = observer;
    view->dialogObserverData = data;
}

void WebKitGTKReplyToDialog(WebKitGTKView *view, uint32_t tag, int accepted, const char *text)
{
    unsigned char flag = accepted != 0;
    if (!queueMessage(view, WebKitGTKDialogReply, tag, &flag, 1, text, strlen(text) + 1))
        disconnect(view);
}

void WebKitGTKObserveMessages(WebKitGTKView *view, WebKitGTKMessageObserver observer, void *data)
{
    view->messageObserver = observer;
    view->messageObserverData = data;
}

void WebKitGTKReplyToMessage(WebKitGTKView *view, uint32_t tag, const char *text, int isError)
{
    unsigned char flag = isError != 0;
    if (!queueMessage(view, WebKitGTKPageMessageReply, tag, &flag, 1, text, strlen(text) + 1))
        disconnect(view);
}

void WebKitGTKSetMessageHandlers(WebKitGTKView *view, const void *records, size_t length)
{
    if (!queueMessage(view, WebKitGTKMessageHandlers, 0, records, length, NULL, 0))
        disconnect(view);
}

void WebKitGTKSetInspectable(WebKitGTKView *view, int inspectable)
{
    unsigned char enabled = inspectable != 0;
    if (!queueMessage(view, WebKitGTKInspectable, 0, &enabled, sizeof(enabled), NULL, 0))
        disconnect(view);
}

void WebKitGTKShowInspector(WebKitGTKView *view)
{
    if (!queueMessage(view, WebKitGTKOpenInspector, 0, NULL, 0, NULL, 0))
        disconnect(view);
}

void WebKitGTKHideInspector(WebKitGTKView *view)
{
    if (!queueMessage(view, WebKitGTKCloseInspector, 0, NULL, 0, NULL, 0))
        disconnect(view);
}

int WebKitGTKSetCustomCharset(WebKitGTKView *view, const char *charset)
{
    const char *value = charset ? charset : "";
    return queueMessage(view, WebKitGTKCustomCharset, 0, value, strlen(value) + 1, NULL, 0);
}

void WebKitGTKSetJavaScriptEnabled(WebKitGTKView *view, int enabled)
{
    unsigned char value = enabled != 0;
    if (!queueMessage(view, WebKitGTKJavaScriptEnabled, 0, &value, sizeof(value), NULL, 0))
        disconnect(view);
}

void WebKitGTKSetMediaSourceEnabled(WebKitGTKView *view, int enabled)
{
    unsigned char value = enabled != 0;
    if (!queueMessage(view, WebKitGTKMediaSourceEnabled, 0, &value, sizeof(value), NULL, 0))
        disconnect(view);
}

void WebKitGTKSetFullScreenEnabled(WebKitGTKView *view, int enabled)
{
    unsigned char value = enabled != 0;
    if (!queueMessage(view, WebKitGTKFullScreenEnabled, 0, &value, sizeof(value), NULL, 0))
        disconnect(view);
}

void WebKitGTKSetSpellCheckingEnabled(WebKitGTKView *view, int enabled)
{
    unsigned char value = enabled != 0;
    if (!queueMessage(view, WebKitGTKSpellCheckingEnabled, 0, &value, sizeof(value), NULL, 0))
        disconnect(view);
}

void WebKitGTKSetStorageBlockingPolicy(WebKitGTKView *view, unsigned policy)
{
    unsigned char value = policy;
    if (!queueMessage(view, WebKitGTKStorageBlockingPolicy, 0, &value, sizeof(value), NULL, 0))
        disconnect(view);
}

void WebKitGTKSetPlatformFeature(WebKitGTKView *view, const char *identifier, int enabled)
{
    unsigned char value = enabled != 0;
    if (!queueMessage(view, WebKitGTKPlatformFeature, 0, &value, sizeof(value), identifier, strlen(identifier) + 1))
        disconnect(view);
}

void WebKitGTKSetMediaDevicesEnabled(WebKitGTKView *view, int enabled)
{
    unsigned char value = enabled != 0;
    if (!queueMessage(view, WebKitGTKMediaDevicesEnabled, 0, &value, sizeof(value), NULL, 0))
        disconnect(view);
}

void WebKitGTKSetCompositingIndicators(WebKitGTKView *view, int enabled)
{
    unsigned char value = enabled != 0;
    if (!queueMessage(view, WebKitGTKCompositingIndicators, 0, &value, sizeof(value), NULL, 0))
        disconnect(view);
}

void WebKitGTKSetAudioMuted(WebKitGTKView *view, int muted)
{
    uint8_t value = muted != 0;
    if (!queueMessage(view, WebKitGTKAudioMuted, 0, &value, sizeof(value), NULL, 0))
        disconnect(view);
}

void WebKitGTKStopMediaCapture(WebKitGTKView *view)
{
    if (!queueMessage(view, WebKitGTKStopCapture, 0, NULL, 0, NULL, 0))
        disconnect(view);
}

void WebKitGTKSetMinimumFontSize(WebKitGTKView *view, uint32_t size)
{
    if (!queueMessage(view, WebKitGTKMinimumFontSize, 0, &size, sizeof(size), NULL, 0))
        disconnect(view);
}

void WebKitGTKSetEditable(WebKitGTKView *view, int editable)
{
    unsigned char value = editable != 0;
    if (!queueMessage(view, WebKitGTKEditable, 0, &value, sizeof(value), NULL, 0))
        disconnect(view);
}

void WebKitGTKSetDrawsBackground(WebKitGTKView *view, int drawsBackground)
{
    unsigned char value = drawsBackground != 0;
    if (!queueMessage(view, WebKitGTKDrawsBackground, 0, &value, sizeof(value), NULL, 0))
        disconnect(view);
}

void WebKitGTKSetZoom(WebKitGTKView *view, double zoom, int textOnly)
{
    uint32_t command = textOnly ? WebKitGTKTextZoom : WebKitGTKPageZoom;
    if (!queueMessage(view, command, 0, &zoom, sizeof(zoom), NULL, 0))
        disconnect(view);
}

void WebKitGTKSetBackForwardNavigationGestures(WebKitGTKView *view, int enabled)
{
    unsigned char value = enabled != 0;
    if (!queueMessage(view, WebKitGTKBackForwardNavigationGestures, 0, &value, sizeof(value), NULL, 0))
        disconnect(view);
}

void WebKitGTKSetFontFamily(WebKitGTKView *view, const char *family, int fixedPitch)
{
    if (family && !queueMessage(view, WebKitGTKFontFamily, fixedPitch != 0,
            family, strlen(family) + 1, NULL, 0))
        disconnect(view);
}

void WebKitGTKSetDefaultFontSize(WebKitGTKView *view, uint32_t size, int fixedPitch)
{
    if (!queueMessage(view, WebKitGTKDefaultFontSize, fixedPitch != 0,
            &size, sizeof(size), NULL, 0))
        disconnect(view);
}

void WebKitGTKSetUserAgent(WebKitGTKView *view, const char *custom, const char *applicationName)
{
    const char *agent = custom ? custom : "";
    const char *application = applicationName ? applicationName : "";
    if (!queueMessage(view, WebKitGTKUserAgent, 0, agent, strlen(agent) + 1,
        application, strlen(application) + 1))
        disconnect(view);
}

void WebKitGTKSetUserScripts(WebKitGTKView *view, const void *records, size_t length)
{
    if (!queueMessage(view, WebKitGTKUserScripts, 0, records, length, NULL, 0))
        disconnect(view);
}

void WebKitGTKSendKey(WebKitGTKView *view, const WebKitGTKKeyEvent *event)
{
    queueMessage(view, WebKitGTKKeyboardInput, 0, event, sizeof(*event), NULL, 0);
}

void WebKitGTKSendPointer(WebKitGTKView *view, const WebKitGTKPointerEvent *event)
{
    queueMessage(view, WebKitGTKPointerInput, 0, event, sizeof(*event), NULL, 0);
}

void WebKitGTKStop(WebKitGTKView *view)
{
    queueMessage(view, WebKitGTKStopLoad, 0, NULL, 0, NULL, 0);
}

void WebKitGTKObserveState(WebKitGTKView *view, WebKitGTKStateObserver observer, void *data)
{
    view->stateObserver = observer;
    view->stateObserverData = data;
}

WebKitGTKPageState WebKitGTKGetPageState(WebKitGTKView *view)
{
    return view->state;
}

unsigned long WebKitGTKPaintRevision(WebKitGTKView *view)
{
    return view->paintRevision;
}

static void queueBinaryRequest(WebKitGTKView *view, uint32_t command,
    const void *first, size_t firstLength, const void *second, size_t secondLength,
    WebKitGTKBinaryReply reply, void *data)
{
    struct BinaryRequest *request = malloc(sizeof(*request));
    uint32_t tag = ++view->nextTag;
    if (!request || !queueMessage(view, command, tag, first, firstLength, second, secondLength)) {
        free(request);
        reply(NULL, 0, data);
        return;
    }
    *request = (struct BinaryRequest){ view->binaryRequests, reply, data, tag };
    view->binaryRequests = request;
}

void WebKitGTKTakeSnapshot(WebKitGTKView *view, WebKitGTKSnapshotOptions options,
    WebKitGTKBinaryReply reply, void *data)
{
    queueBinaryRequest(view, WebKitGTKSnapshotRequest, &options, sizeof(options), NULL, 0, reply, data);
}

void WebKitGTKSetITPEnabled(WebKitGTKView *view, int enabled)
{
    unsigned char value = enabled != 0;
    if (!queueMessage(view, WebKitGTKSetITP, 0, &value, sizeof(value), NULL, 0))
        disconnect(view);
}

void WebKitGTKGetITPSummary(WebKitGTKView *view, WebKitGTKBinaryReply reply, void *data)
{
    queueBinaryRequest(view, WebKitGTKITPRequest, NULL, 0, NULL, 0, reply, data);
}

void WebKitGTKGetSubresourceDomains(WebKitGTKView *view, WebKitGTKBinaryReply reply, void *data)
{
    queueBinaryRequest(view, WebKitGTKSubresourceDomainsRequest, NULL, 0, NULL, 0, reply, data);
}

void WebKitGTKClearSubresourceDomains(WebKitGTKView *view)
{
    if (!queueMessage(view, WebKitGTKClearSubresourceDomainsRequest, 0, NULL, 0, NULL, 0))
        disconnect(view);
}

void WebKitGTKSetCookiePolicy(WebKitGTKView *view, uint32_t policy, WebKitGTKBinaryReply reply, void *data)
{
    if (reply)
        queueBinaryRequest(view, WebKitGTKSetCookieAcceptPolicy, &policy, sizeof(policy), NULL, 0, reply, data);
    else if (!queueMessage(view, WebKitGTKSetCookieAcceptPolicy, 0, &policy, sizeof(policy), NULL, 0))
        disconnect(view);
}

void WebKitGTKGetCookies(WebKitGTKView *view, const char *uri, WebKitGTKBinaryReply reply, void *data)
{
    const char *value = uri ? uri : "";
    queueBinaryRequest(view, WebKitGTKCookiesRequest, value, strlen(value) + 1, NULL, 0, reply, data);
}

void WebKitGTKFind(WebKitGTKView *view, const char *query, uint32_t options,
    WebKitGTKBinaryReply reply, void *data)
{
    queueBinaryRequest(view, WebKitGTKFindRequest, &options, sizeof(options), query, strlen(query) + 1, reply, data);
}

unsigned char *WebKitGTKCopyPNG(WebKitGTKView *view, size_t *length)
{
    unsigned char *frame = view->frame;
    *length = view->frameLength;
    view->frame = NULL;
    view->frameLength = 0;
    return frame;
}

void WebKitGTKFree(void *buffer)
{
    free(buffer);
}
