#include <AE/AE.h>
#include <CarbonCore/MacErrors.h>
#include <stdint.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

struct DescriptorStorage {
    // The public handle points to this first member.
    AEDataStorageType data;
    Size size;
    struct EventFields *event;
    unsigned char bytes[];
};

struct EventField {
    struct EventField *next;
    AEKeyword keyword;
    AEDesc value;
};

struct EventFields {
    struct EventField *attributes;
    struct EventField *parameters;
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
    storage->event = NULL;
    if (dataSize)
        memcpy(storage->bytes, dataPtr, (size_t)dataSize);

    *result = (AEDesc){typeCode, &storage->data};
    return noErr;
}

OSErr AEDisposeDesc(AEDesc *theAEDesc) {
    if (!theAEDesc)
        return paramErr;

    struct DescriptorStorage *storage = (struct DescriptorStorage *)theAEDesc->dataHandle;
    if (storage && storage->event) {
        struct EventField *lists[] = {storage->event->attributes, storage->event->parameters};
        for (size_t i = 0; i < sizeof(lists) / sizeof(*lists); ++i) {
            while (lists[i]) {
                struct EventField *entry = lists[i];
                lists[i] = entry->next;
                AEDisposeDesc(&entry->value);
                free(entry);
            }
        }
        free(storage->event);
    }
    free(storage);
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
    if (storage->event)
        return errAEWrongDataType;
    Size count = storage->size < maximumSize ? storage->size : maximumSize;
    if (count)
        memcpy(dataPtr, storage->bytes, (size_t)count);
    return noErr;
}

static struct EventFields *getEvent(const AppleEvent *event) {
    if (!event || event->descriptorType != typeAppleEvent || !event->dataHandle)
        return NULL;
    return ((struct DescriptorStorage *)event->dataHandle)->event;
}

static struct EventField **findField(struct EventField **link, AEKeyword keyword) {
    while (*link && (*link)->keyword != keyword)
        link = &(*link)->next;
    return link;
}

static OSErr putField(struct EventField **head, AEKeyword keyword, const AEDesc *value) {
    AEDesc copy;
    OSErr status = AEDuplicateDesc(value, &copy);
    if (status != noErr)
        return status;

    struct EventField **link = findField(head, keyword);
    if (*link) {
        AEDisposeDesc(&(*link)->value);
    } else {
        *link = calloc(1, sizeof(**link));
        if (!*link) {
            AEDisposeDesc(&copy);
            return memFullErr;
        }
        (*link)->keyword = keyword;
    }
    (*link)->value = copy;
    return noErr;
}

static OSErr getField(const struct EventField *field, AEKeyword keyword,
                     DescType desiredType, AEDesc *result) {
    if (!result)
        return paramErr;
    *result = (AEDesc){typeNull, NULL};
    while (field && field->keyword != keyword)
        field = field->next;
    if (!field)
        return errAEDescNotFound;
    if (desiredType != typeWildCard && desiredType != field->value.descriptorType)
        return errAECoercionFail;
    return AEDuplicateDesc(&field->value, result);
}

static OSErr createEventStorage(AppleEvent *event) {
    OSErr status = AECreateDesc(typeAppleEvent, NULL, 0, event);
    if (status != noErr)
        return status;
    struct DescriptorStorage *storage = (struct DescriptorStorage *)event->dataHandle;
    storage->event = calloc(1, sizeof(*storage->event));
    if (!storage->event) {
        AEDisposeDesc(event);
        return memFullErr;
    }
    return noErr;
}

OSErr AEDuplicateDesc(const AEDesc *source, AEDesc *result) {
    if (!result || source == result)
        return paramErr;
    *result = (AEDesc){typeNull, NULL};
    if (!source)
        return paramErr;
    const struct DescriptorStorage *storage = (const struct DescriptorStorage *)source->dataHandle;
    if (!storage || !storage->event) {
        return AECreateDesc(source->descriptorType, storage ? storage->bytes : NULL,
                            storage ? storage->size : 0, result);
    }

    OSErr status = createEventStorage(result);
    if (status != noErr)
        return status;
    struct EventFields *copy = getEvent(result);
    const struct EventField *lists[] = {storage->event->attributes, storage->event->parameters};
    struct EventField **heads[] = {&copy->attributes, &copy->parameters};
    for (size_t i = 0; i < sizeof(lists) / sizeof(*lists); ++i) {
        for (const struct EventField *entry = lists[i]; entry; entry = entry->next) {
            status = putField(heads[i], entry->keyword, &entry->value);
            if (status != noErr) {
                AEDisposeDesc(result);
                return status;
            }
            heads[i] = &(*heads[i])->next;
        }
    }
    return noErr;
}

OSErr AEPutAttributeDesc(AppleEvent *event, AEKeyword keyword, const AEDesc *value) {
    struct EventFields *fields = getEvent(event);
    return fields ? putField(&fields->attributes, keyword, value) : errAEWrongDataType;
}

OSErr AEGetAttributeDesc(const AppleEvent *event, AEKeyword keyword,
                        DescType desiredType, AEDesc *result) {
    struct EventFields *fields = getEvent(event);
    if (!fields) {
        if (result)
            *result = (AEDesc){typeNull, NULL};
        return errAEWrongDataType;
    }
    return getField(fields->attributes, keyword, desiredType, result);
}

OSErr AEPutParamDesc(AppleEvent *event, AEKeyword keyword, const AEDesc *value) {
    struct EventFields *fields = getEvent(event);
    return fields ? putField(&fields->parameters, keyword, value) : errAEWrongDataType;
}

OSErr AEGetParamDesc(const AppleEvent *event, AEKeyword keyword,
                    DescType desiredType, AEDesc *result) {
    struct EventFields *fields = getEvent(event);
    if (!fields) {
        if (result)
            *result = (AEDesc){typeNull, NULL};
        return errAEWrongDataType;
    }
    return getField(fields->parameters, keyword, desiredType, result);
}

OSErr AEDeleteParam(AppleEvent *event, AEKeyword keyword) {
    struct EventFields *fields = getEvent(event);
    if (!fields)
        return errAEWrongDataType;
    struct EventField **link = findField(&fields->parameters, keyword);
    struct EventField *entry = *link;
    if (!entry)
        return errAEDescNotFound;
    *link = entry->next;
    AEDisposeDesc(&entry->value);
    free(entry);
    return noErr;
}

OSErr AECreateAppleEvent(AEEventClass eventClass, AEEventID eventID, const AEAddressDesc *target,
                         AEReturnID returnID, AETransactionID transactionID, AppleEvent *result) {
    if (!result || target == result)
        return paramErr;
    *result = (AppleEvent){typeNull, NULL};
    OSErr status = createEventStorage(result);
    if (status != noErr)
        return status;

    if (returnID == kAutoGenerateReturnID) {
        static uint32_t nextReturnID;
        returnID = (AEReturnID)(__atomic_fetch_add(&nextReturnID, 1, __ATOMIC_RELAXED) % INT16_MAX + 1);
    }
    const struct {
        AEKeyword keyword;
        DescType type;
        const void *value;
        Size size;
    } attributes[] = {
        {keyEventClassAttr, typeType, &eventClass, sizeof(eventClass)},
        {keyEventIDAttr, typeType, &eventID, sizeof(eventID)},
        {keyReturnIDAttr, typeSInt16, &returnID, sizeof(returnID)},
        {keyTransactionIDAttr, typeSInt32, &transactionID, sizeof(transactionID)},
    };
    if (target)
        status = AEPutAttributeDesc(result, keyAddressAttr, target);
    for (size_t i = 0; status == noErr && i < sizeof(attributes) / sizeof(*attributes); ++i) {
        AEDesc value;
        status = AECreateDesc(attributes[i].type, attributes[i].value, attributes[i].size, &value);
        if (status == noErr)
            status = AEPutAttributeDesc(result, attributes[i].keyword, &value);
        AEDisposeDesc(&value);
    }
    if (status != noErr)
        AEDisposeDesc(result);
    return status;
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

static OSErr readAttribute(const AppleEvent *event, AEKeyword keyword,
                           DescType type, void *value, Size size) {
    AEDesc attribute;
    OSErr status = AEGetAttributeDesc(event, keyword, type, &attribute);
    if (status == noErr) {
        status = AEGetDescDataSize(&attribute) == size
            ? AEGetDescData(&attribute, value, size) : errAEWrongDataType;
        AEDisposeDesc(&attribute);
    }
    return status;
}

static OSErr checkLocalTarget(const AppleEvent *event) {
    AEDesc address;
    OSErr status = AEGetAttributeDesc(event, keyAddressAttr, typeWildCard, &address);
    if (status != noErr)
        return status;

    if (address.descriptorType == typeProcessSerialNumber) {
        // ProcessSerialNumber consists of two UInt32 words. {0, 2} is kCurrentProcess.
        UInt32 serial[2];
        status = AEGetDescDataSize(&address) == sizeof(serial)
            ? AEGetDescData(&address, serial, sizeof(serial)) : errAEWrongDataType;
        if (status == noErr && (serial[0] != 0 || serial[1] != 2))
            status = unimpErr;
    } else if (address.descriptorType == typeKernelProcessID) {
        SInt32 pid;
        status = AEGetDescDataSize(&address) == sizeof(pid)
            ? AEGetDescData(&address, &pid, sizeof(pid)) : errAEWrongDataType;
        if (status == noErr && pid != getpid())
            status = unimpErr;
    } else {
        status = errAEUnknownAddressType;
    }
    AEDisposeDesc(&address);
    return status;
}

static OSErr dispatchEvent(const AppleEvent *event, AppleEvent *reply,
                           AEEventClass eventClass, AEEventID eventID) {
    const AEEventClass classes[] = {eventClass, eventClass, typeWildCard, typeWildCard};
    const AEEventID ids[] = {eventID, typeWildCard, eventID, typeWildCard};
    for (Boolean system = 0; system <= 1; ++system) {
        for (size_t i = 0; i < sizeof(classes) / sizeof(*classes); ++i) {
            AEEventHandlerUPP callback;
            SRefCon refcon;
            if (AEGetEventHandler(classes[i], ids[i], &callback, &refcon, system) == noErr) {
                OSErr status = callback(event, reply, refcon);
                if (status != errAEEventNotHandled)
                    return status;
            }
        }
    }
    return errAEEventNotHandled;
}

OSStatus AESendMessage(const AppleEvent *event, AppleEvent *reply, AESendMode sendMode, long timeoutInTicks) {
    // Direct dispatch runs synchronously on the sender's thread without an IPC timeout.
    (void)timeoutInTicks;
    unsigned replyMode = sendMode & kAEWaitReply;
    if (!event || event == reply || !replyMode || (replyMode == kAEWaitReply && !reply))
        return paramErr;
    if (reply)
        *reply = (AppleEvent){typeNull, NULL};
    if (replyMode == kAEQueueReply || (sendMode & kAEDontExecute))
        return unimpErr;

    OSErr status = checkLocalTarget(event);
    if (status != noErr)
        return status;

    AEEventClass eventClass;
    AEEventID eventID;
    status = readAttribute(event, keyEventClassAttr, typeType, &eventClass, sizeof(eventClass));
    if (status == noErr)
        status = readAttribute(event, keyEventIDAttr, typeType, &eventID, sizeof(eventID));
    if (status != noErr)
        return status;
    if (eventClass == typeWildCard || eventID == typeWildCard)
        return paramErr;

    AppleEvent response = {typeNull, NULL};
    if (replyMode == kAEWaitReply) {
        AEReturnID returnID;
        AETransactionID transactionID;
        status = readAttribute(event, keyReturnIDAttr, typeSInt16, &returnID, sizeof(returnID));
        if (status == noErr)
            status = readAttribute(event, keyTransactionIDAttr, typeSInt32, &transactionID, sizeof(transactionID));
        if (status == noErr)
            status = AECreateAppleEvent(kCoreEventClass, kAEAnswer, NULL, returnID, transactionID, &response);
        if (status != noErr)
            return status;
    }

    status = dispatchEvent(event, &response, eventClass, eventID);
    if (replyMode == kAEWaitReply && status != errAEEventNotHandled) {
        struct EventFields *fields = getEvent(&response);
        if (!fields) {
            AEDisposeDesc(&response);
            return errAEWrongDataType;
        }
        if (status != noErr && !*findField(&fields->parameters, keyErrorNumber)) {
            SInt32 errorNumber = status;
            AEDesc error;
            status = AECreateDesc(typeSInt32, &errorNumber, sizeof(errorNumber), &error);
            if (status == noErr)
                status = AEPutParamDesc(&response, keyErrorNumber, &error);
            AEDisposeDesc(&error);
        } else {
            status = noErr;
        }
        if (status == noErr) {
            *reply = response;
            return noErr;
        }
    }
    AEDisposeDesc(&response);
    return status;
}
