#include <AE/AE.h>
#include <CarbonCore/MacErrors.h>
#include <stdint.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

struct DescriptorStorage {
    // The public handle points to this first member.
    AEDataStorageType data;
    Size size;
    unsigned char bytes[];
};

struct EventHandler {
    struct EventHandler *next;
    AEEventClass eventClass;
    AEEventID eventID;
    AEEventHandlerUPP callback;
    SRefCon refcon;
};

static pthread_mutex_t eventHandlersLock = PTHREAD_MUTEX_INITIALIZER;
static struct EventHandler *eventHandlers[2];

// Return the link for an exact class and ID pair. The caller holds the lock.
static struct EventHandler **findEventHandler(AEEventClass eventClass, AEEventID eventID, Boolean system) {
    struct EventHandler **link = &eventHandlers[system != 0];
    while (*link && ((*link)->eventClass != eventClass || (*link)->eventID != eventID))
        link = &(*link)->next;
    return link;
}

OSErr AECreateDesc(DescType typeCode, const void *dataPtr, Size dataSize, AEDesc *result) {
    if (!result)
        return paramErr;

    *result = (AEDesc){typeNull, NULL};
    if (dataSize < 0 || (dataSize && !dataPtr))
        return paramErr;
    if (typeCode == typeNull)
        return noErr;

    struct DescriptorStorage *storage;
    if ((uintmax_t)dataSize > SIZE_MAX - sizeof(*storage))
        return memFullErr;
    storage = malloc(sizeof(*storage) + (size_t)dataSize);
    if (!storage)
        return memFullErr;

    storage->data = (AEDataStorageType)storage->bytes;
    storage->size = dataSize;
    if (dataSize)
        memcpy(storage->bytes, dataPtr, (size_t)dataSize);

    *result = (AEDesc){typeCode, &storage->data};
    return noErr;
}

OSErr AEDisposeDesc(AEDesc *theAEDesc) {
    if (!theAEDesc)
        return paramErr;

    free(theAEDesc->dataHandle);
    *theAEDesc = (AEDesc){typeNull, NULL};
    return noErr;
}

Size AEGetDescDataSize(const AEDesc *theAEDesc) {
    if (!theAEDesc || !theAEDesc->dataHandle)
        return 0;

    const struct DescriptorStorage *storage = (const struct DescriptorStorage *)theAEDesc->dataHandle;
    return storage->size;
}

OSErr AEGetDescData(const AEDesc *theAEDesc, void *dataPtr, Size maximumSize) {
    if (!theAEDesc || maximumSize < 0 || (maximumSize && !dataPtr))
        return paramErr;
    if (!theAEDesc->dataHandle)
        return noErr;

    const struct DescriptorStorage *storage = (const struct DescriptorStorage *)theAEDesc->dataHandle;
    Size count = storage->size < maximumSize ? storage->size : maximumSize;
    if (count)
        memcpy(dataPtr, storage->bytes, (size_t)count);
    return noErr;
}

OSErr AEInstallEventHandler(
  AEEventClass theAEEventClass,
  AEEventID theAEEventID,
  AEEventHandlerUPP handler,
  SRefCon handlerRefcon,
  Boolean isSysHandler
) {
    if (!handler)
        return paramErr;

    pthread_mutex_lock(&eventHandlersLock);
    struct EventHandler **link = findEventHandler(theAEEventClass, theAEEventID, isSysHandler);
    if (!*link) {
        *link = malloc(sizeof(**link));
        if (!*link) {
            pthread_mutex_unlock(&eventHandlersLock);
            return memFullErr;
        }
        (*link)->next = NULL;
    }
    **link = (struct EventHandler){(*link)->next, theAEEventClass, theAEEventID, handler, handlerRefcon};
    pthread_mutex_unlock(&eventHandlersLock);
    return noErr;
}

OSErr AEGetEventHandler(AEEventClass eventClass, AEEventID eventID,
                        AEEventHandlerUPP *handler, SRefCon *handlerRefcon, Boolean isSysHandler) {
    if (!handler || !handlerRefcon)
        return paramErr;

    pthread_mutex_lock(&eventHandlersLock);
    const struct EventHandler *entry = *findEventHandler(eventClass, eventID, isSysHandler);
    OSErr result = errAEHandlerNotFound;
    if (entry) {
        *handler = entry->callback;
        *handlerRefcon = entry->refcon;
        result = noErr;
    }
    pthread_mutex_unlock(&eventHandlersLock);
    return result;
}

OSErr AERemoveEventHandler(AEEventClass eventClass, AEEventID eventID,
                           AEEventHandlerUPP handler, Boolean isSysHandler) {
    pthread_mutex_lock(&eventHandlersLock);
    struct EventHandler **link = findEventHandler(eventClass, eventID, isSysHandler);
    struct EventHandler *entry = *link;
    OSErr result = errAEHandlerNotFound;
    if (entry && (!handler || entry->callback == handler)) {
        *link = entry->next;
        free(entry);
        result = noErr;
    }
    pthread_mutex_unlock(&eventHandlersLock);
    return result;
}
