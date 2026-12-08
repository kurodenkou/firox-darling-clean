/*
 * Local, read-only records for the legacy Directory Service API.
 */

#include <DirectoryService/DirectoryService.h>
#include <CoreFoundation/CoreFoundation.h>
#include <errno.h>
#include <stddef.h>
#include <pthread.h>
#include <pwd.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include "si_module.h"

typedef struct ListNode {
    UInt32 capacity;
    UInt32 length;
    struct ListNode *previous;
    struct ListNode *next;
    UInt32 type;
    UInt32 script;
    char string[];
} ListNode;

typedef enum { Directory, Node, Attributes, Values } ReferenceType;
typedef struct Reference {
    UInt32 id;
    UInt32 directory;
    UInt32 node;
    ReferenceType type;
    CFTypeRef payload;
    struct Reference *next;
} Reference;

static pthread_mutex_t referenceLock = PTHREAD_MUTEX_INITIALIZER;
static Reference *references;
static UInt32 nextReference;

static Reference *findReference(UInt32 id, ReferenceType type)
{
    for (Reference *ref = references; ref; ref = ref->next)
        if (ref->id == id && ref->type == type)
            return ref;
    return NULL;
}

static UInt32 addReference(ReferenceType type, UInt32 parent, ReferenceType parentType, CFTypeRef payload)
{
    Reference *ref = calloc(1, sizeof(*ref));
    if (!ref)
        return 0;
    pthread_mutex_lock(&referenceLock);
    Reference *owner = type == Directory ? NULL : findReference(parent, parentType);
    if ((type != Directory && !owner) || nextReference == UINT32_MAX) {
        pthread_mutex_unlock(&referenceLock);
        free(ref);
        return 0;
    }
    ref->id = ++nextReference;
    ref->directory = owner ? owner->directory : ref->id;
    ref->node = type == Node ? ref->id : (owner ? owner->node : 0);
    ref->type = type;
    ref->payload = payload ? CFRetain(payload) : NULL;
    ref->next = references;
    references = ref;
    UInt32 id = ref->id;
    pthread_mutex_unlock(&referenceLock);
    return id;
}

static bool exists(UInt32 id, ReferenceType type)
{
    pthread_mutex_lock(&referenceLock);
    bool found = findReference(id, type) != NULL;
    pthread_mutex_unlock(&referenceLock);
    return found;
}

static CFTypeRef copyReferencePayload(UInt32 id, ReferenceType type, UInt32 node)
{
    pthread_mutex_lock(&referenceLock);
    Reference *ref = findReference(id, type);
    CFTypeRef value = ref && ref->node == node && ref->payload ? CFRetain(ref->payload) : NULL;
    pthread_mutex_unlock(&referenceLock);
    return value;
}

static tDirStatus closeReference(UInt32 id, ReferenceType type)
{
    pthread_mutex_lock(&referenceLock);
    if (!findReference(id, type)) {
        pthread_mutex_unlock(&referenceLock);
        return eDSInvalidReference;
    }
    for (Reference **link = &references; *link;) {
        Reference *ref = *link;
        if (ref->id == id || (type == Directory && ref->directory == id) ||
            (type == Node && ref->node == id)) {
            *link = ref->next;
            if (ref->payload)
                CFRelease(ref->payload);
            free(ref);
        } else {
            link = &ref->next;
        }
    }
    pthread_mutex_unlock(&referenceLock);
    return eDSNoErr;
}

tDataBufferPtr dsDataBufferAllocate(tDirReference dir, UInt32 capacity)
{
    if (capacity > SIZE_MAX - sizeof(tDataBuffer))
        return NULL;
    tDataBufferPtr buffer = calloc(1, sizeof(*buffer) + (size_t)capacity);
    if (buffer)
        buffer->fBufferSize = capacity;
    return buffer;
}

tDirStatus dsDataBufferDeAllocate(tDirReference dir, tDataBufferPtr buffer)
{
    if (!buffer)
        return eDSNullDataBuff;
    free(buffer);
    return eDSNoErr;
}

tDataNodePtr dsDataNodeAllocateString(tDirReference dir, const char *string)
{
    size_t length = string ? strlen(string) : 0;
    if (length > UINT32_MAX)
        return NULL;
    tDataNodePtr node = dsDataBufferAllocate(dir, (UInt32)length);
    if (node && length) {
        memcpy(node->fBufferData, string, length);
        node->fBufferLength = (UInt32)length;
    }
    return node;
}

tDirStatus dsDataNodeDeAllocate(tDirReference dir, tDataNodePtr node)
{
    return node ? dsDataBufferDeAllocate(dir, node) : eDSNullParameter;
}

tDataListPtr dsDataListAllocate(tDirReference dir)
{
    return calloc(1, sizeof(tDataList));
}

tDirStatus dsDataListDeallocate(tDirReference dir, tDataListPtr list)
{
    if (!list)
        return eDSNullDataList;
    ListNode *node = (ListNode *)list->fDataListHead;
    while (node) {
        ListNode *next = node->next;
        free(node);
        node = next;
    }
    list->fDataListHead = NULL;
    list->fDataNodeCount = 0;
    return eDSNoErr;
}

tDataListPtr dsBuildListFromStrings(tDirReference dir, const char *first, ...)
{
    tDataListPtr list = dsDataListAllocate(dir);
    if (!list)
        return NULL;

    ListNode *previous = NULL;
    va_list args;
    va_start(args, first);
    for (const char *value = first; value; value = va_arg(args, const char *)) {
        size_t length = strlen(value);
        ListNode *node = length < UINT32_MAX && length < SIZE_MAX - sizeof(*node)
            ? calloc(1, sizeof(*node) + length + 1) : NULL;
        if (!node) {
            dsDataListDeallocate(dir, list);
            free(list);
            list = NULL;
            break;
        }
        node->length = node->capacity = (UInt32)length;
        node->script = 2; // DirectoryService's ASCII list-node encoding.
        memcpy(node->string, value, length + 1);
        node->previous = previous;
        if (previous)
            previous->next = node;
        else
            list->fDataListHead = (tDataNodePtr)node;
        previous = node;
        list->fDataNodeCount++;
    }
    va_end(args);
    return list;
}

static bool containsString(tDataListPtr list, const char *value)
{
    if (!list)
        return false;
    size_t length = strlen(value);
    const ListNode *node = (const ListNode *)list->fDataListHead;
    for (UInt32 i = 0; node && i < list->fDataNodeCount; i++, node = node->next)
        if (node->length == length && memcmp(node->string, value, length) == 0)
            return true;
    return false;
}

static bool nodeEquals(tDataNodePtr node, const char *value)
{
    return node && node->fBufferLength <= node->fBufferSize &&
        node->fBufferLength == strlen(value) &&
        memcmp(node->fBufferData, value, node->fBufferLength) == 0;
}

static tDirStatus writePlist(CFPropertyListRef plist, tDataBufferPtr buffer)
{
    CFDataRef data = CFPropertyListCreateData(NULL, plist, kCFPropertyListBinaryFormat_v1_0, 0, NULL);
    if (!data)
        return eMemoryAllocError;
    CFIndex length = CFDataGetLength(data);
    tDirStatus result = eDSBufferTooSmall;
    if (length <= buffer->fBufferSize) {
        CFDataGetBytes(data, CFRangeMake(0, length), (UInt8 *)buffer->fBufferData);
        buffer->fBufferLength = (UInt32)length;
        result = eDSNoErr;
    }
    CFRelease(data);
    return result;
}

static CFPropertyListRef copyPlist(tDataBufferPtr buffer, CFTypeID expectedType)
{
    if (!buffer || !buffer->fBufferLength || buffer->fBufferLength > buffer->fBufferSize)
        return NULL;
    CFDataRef data = CFDataCreateWithBytesNoCopy(NULL, (const UInt8 *)buffer->fBufferData,
                                               buffer->fBufferLength, kCFAllocatorNull);
    if (!data)
        return NULL;
    CFPropertyListRef result = CFPropertyListCreateWithData(NULL, data, kCFPropertyListImmutable, NULL, NULL);
    CFRelease(data);
    if (result && CFGetTypeID(result) != expectedType) {
        CFRelease(result);
        return NULL;
    }
    return result;
}

tDirStatus dsOpenDirService(tDirReference *out)
{
    if (!out)
        return eDSNullParameter;
    *out = addReference(Directory, 0, Directory, NULL);
    return *out ? eDSNoErr : eMemoryAllocError;
}

tDirStatus dsVerifyDirRefNum(tDirReference dir)
{
    return exists(dir, Directory) ? eDSNoErr : eDSInvalidReference;
}

tDirStatus dsCloseDirService(tDirReference dir)
{
    return closeReference(dir, Directory);
}

tDirStatus dsFindDirNodes(tDirReference dir, tDataBufferPtr buffer, tDataListPtr pattern,
                         tDirPatternMatch match, UInt32 *count, tContextData *continuation)
{
    if (!exists(dir, Directory))
        return eDSInvalidReference;
    if (!buffer)
        return eDSNullDataBuff;
    if (!count)
        return eDSNullParameter;
    if (continuation && *continuation)
        return eDSInvalidContinueData;
    *count = 0;
    buffer->fBufferLength = 0;

    CFStringRef name;
    switch (match) {
    case eDSAuthenticationSearchNodeName:
    case eDSNetworkSearchNodeName:
        name = CFSTR("/Search");
        break;
    case eDSLocalNodeNames:
    case eDSLocalHostedNodes:
        name = CFSTR("/Local/Default");
        break;
    default:
        return eDSInvalidPatternMatchType;
    }
    CFArrayRef array = CFArrayCreate(NULL, (const void **)&name, 1, &kCFTypeArrayCallBacks);
    if (!array)
        return eMemoryAllocError;
    tDirStatus status = writePlist(array, buffer);
    CFRelease(array);
    if (status == eDSNoErr)
        *count = 1;
    return status;
}

tDirStatus dsGetDirNodeName(tDirReference dir, tDataBufferPtr buffer, UInt32 index, tDataListPtr *out)
{
    if (!exists(dir, Directory))
        return eDSInvalidReference;
    if (!out)
        return eDSNullParameter;
    *out = NULL;
    CFArrayRef names = copyPlist(buffer, CFArrayGetTypeID());
    if (!names)
        return eDSInvalidBuffFormat;
    tDirStatus status = eDSIndexOutOfRange;
    if (index > 0 && index <= (UInt32)CFArrayGetCount(names)) {
        CFTypeRef name = CFArrayGetValueAtIndex(names, index - 1);
        status = eDSInvalidBuffFormat;
        if (CFGetTypeID(name) == CFStringGetTypeID()) {
            if (CFEqual(name, CFSTR("/Search")))
                *out = dsBuildListFromStrings(dir, "Search", NULL);
            else if (CFEqual(name, CFSTR("/Local/Default")))
                *out = dsBuildListFromStrings(dir, "Local", "Default", NULL);
            status = *out ? eDSNoErr : eMemoryAllocError;
        }
    }
    CFRelease(names);
    return status;
}

tDirStatus dsOpenDirNode(tDirReference dir, tDataListPtr path, tDirNodeReference *out)
{
    if (!exists(dir, Directory))
        return eDSInvalidReference;
    if (!path || !out)
        return eDSNullParameter;
    *out = 0;
    const ListNode *first = (const ListNode *)path->fDataListHead;
    bool search = path->fDataNodeCount == 1 && first && strcmp(first->string, "Search") == 0;
    bool local = path->fDataNodeCount == 2 && first && first->next &&
        strcmp(first->string, "Local") == 0 && strcmp(first->next->string, "Default") == 0;
    if (!search && !local)
        return eDSUnknownNodeName;
    *out = addReference(Node, dir, Directory, NULL);
    return *out ? eDSNoErr : eMemoryAllocError;
}

tDirStatus dsCloseDirNode(tDirNodeReference node)
{
    return closeReference(node, Node);
}

static void addAttribute(CFMutableDictionaryRef attributes, tDataListPtr requested,
                         const char *name, const char *value, bool infoOnly)
{
    if (!value || !containsString(requested, name))
        return;
    CFStringRef key = CFStringCreateWithCString(NULL, name, kCFStringEncodingUTF8);
    CFStringRef string = CFStringCreateWithCString(NULL, value, kCFStringEncodingUTF8);
    if (key && string) {
        CFArrayRef values = CFArrayCreate(NULL, (const void **)&string,
                                         infoOnly ? 0 : 1, &kCFTypeArrayCallBacks);
        if (values) {
            CFDictionarySetValue(attributes, key, values);
            CFRelease(values);
        }
    }
    if (string)
        CFRelease(string);
    if (key)
        CFRelease(key);
}

tDirStatus dsDoAttributeValueSearchWithData(tDirNodeReference node, tDataBufferPtr buffer,
    tDataListPtr records, tDataNodePtr attribute, tDirPatternMatch match, tDataNodePtr pattern,
    tDataListPtr requested, dsBool infoOnly, UInt32 *count, tContextData *continuation)
{
    if (!exists(node, Node))
        return eDSInvalidReference;
    if (!buffer)
        return eDSNullDataBuff;
    if (!records || !attribute || !pattern || !requested || !count)
        return eDSNullParameter;
    if (continuation && *continuation)
        return eDSInvalidContinueData;
    *count = 0;
    buffer->fBufferLength = 0;
    if (match != eDSExact)
        return eDSInvalidPatternMatchType;
    if (!containsString(records, kDSStdRecordTypeUsers))
        return eDSInvalidRecordType;
    if (!pattern->fBufferLength || pattern->fBufferLength > pattern->fBufferSize ||
        memchr(pattern->fBufferData, 0, pattern->fBufferLength))
        return eDSInvalidBuffFormat;

    bool byUID = nodeEquals(attribute, kDS1AttrUniqueID);
    if (!byUID && !nodeEquals(attribute, kDSNAttrRecordName))
        return eNotYetImplemented;

    char *value = strndup(pattern->fBufferData, pattern->fBufferLength);
    if (!value)
        return eMemoryAllocError;
    // Calling getpwuid/getpwnam here would re-enter Directory Services through Libinfo.
    si_mod_t *file = si_module_with_name("file");
    si_item_t *item = NULL;
    if (file && byUID) {
        char *end;
        errno = 0;
        unsigned long uid = strtoul(value, &end, 10);
        if (*value >= '0' && *value <= '9' && *end == '\0' && !errno && uid <= UINT32_MAX)
            item = si_user_byuid(file, (uid_t)uid);
    } else if (file) {
        item = si_user_byname(file, value);
    }
    free(value);
    if (file)
        si_module_release(file);
    if (!item)
        return eDSNoErr;

    const struct passwd *user = (const struct passwd *)(item + 1);
    CFStringRef name = CFStringCreateWithCString(NULL, user->pw_name, kCFStringEncodingUTF8);
    CFMutableDictionaryRef attributes = CFDictionaryCreateMutable(NULL, 0,
        &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    tDirStatus result = eMemoryAllocError;
    if (name && attributes) {
        char uid[16], gid[16];
        snprintf(uid, sizeof(uid), "%u", user->pw_uid);
        snprintf(gid, sizeof(gid), "%u", user->pw_gid);
        addAttribute(attributes, requested, kDSNAttrRecordName, user->pw_name, infoOnly);
        addAttribute(attributes, requested, kDS1AttrUniqueID, uid, infoOnly);
        addAttribute(attributes, requested, kDS1AttrPrimaryGroupID, gid, infoOnly);
        addAttribute(attributes, requested, kDS1AttrNFSHomeDirectory, user->pw_dir, infoOnly);
        addAttribute(attributes, requested, kDS1AttrUserShell, user->pw_shell, infoOnly);
        const void *keys[] = {CFSTR(kDSNAttrRecordName), CFSTR(kDSNAttrRecordType), CFSTR("attributes")};
        const void *values[] = {name, CFSTR(kDSStdRecordTypeUsers), attributes};
        CFDictionaryRef record = CFDictionaryCreate(NULL, keys, values, 3,
            &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        if (record) {
            result = writePlist(record, buffer);
            CFRelease(record);
        }
    }
    if (attributes)
        CFRelease(attributes);
    if (name)
        CFRelease(name);
    si_item_release(item);
    if (result == eDSNoErr)
        *count = 1;
    return result;
}

static char *copyCString(CFTypeRef value)
{
    if (!value || CFGetTypeID(value) != CFStringGetTypeID())
        return NULL;
    CFIndex capacity = CFStringGetMaximumSizeForEncoding(CFStringGetLength(value), kCFStringEncodingUTF8) + 1;
    if (capacity <= 0)
        return NULL;
    char *string = malloc((size_t)capacity);
    if (string && !CFStringGetCString(value, string, capacity, kCFStringEncodingUTF8)) {
        free(string);
        return NULL;
    }
    return string;
}

tDirStatus dsGetRecordEntry(tDirNodeReference node, tDataBufferPtr buffer, UInt32 index,
                            tAttributeListRef *list, tRecordEntryPtr *out)
{
    if (!exists(node, Node))
        return eDSInvalidReference;
    if (!list || !out)
        return eDSNullParameter;
    *out = NULL;
    *list = 0;
    if (index != 1)
        return eDSIndexOutOfRange;

    CFDictionaryRef record = copyPlist(buffer, CFDictionaryGetTypeID());
    if (!record)
        return eDSInvalidBuffFormat;
    char *name = copyCString(CFDictionaryGetValue(record, CFSTR(kDSNAttrRecordName)));
    char *type = copyCString(CFDictionaryGetValue(record, CFSTR(kDSNAttrRecordType)));
    CFTypeRef attributes = CFDictionaryGetValue(record, CFSTR("attributes"));
    tDirStatus result = eDSInvalidBuffFormat;
    if (name && type && strlen(name) < UINT16_MAX && strlen(type) < UINT16_MAX &&
        attributes && CFGetTypeID(attributes) == CFDictionaryGetTypeID()) {
        UInt16 nameLength = (UInt16)strlen(name) + 1;
        UInt16 typeLength = (UInt16)strlen(type) + 1;
        size_t length = sizeof(nameLength) + nameLength + sizeof(typeLength) + typeLength;
        tRecordEntryPtr entry = calloc(1, sizeof(*entry) + length);
        result = eMemoryAllocError;
        if (entry) {
            *list = addReference(Attributes, node, Node, attributes);
            if (*list) {
                char *ptr = entry->fRecordNameAndType.fBufferData;
                memcpy(ptr, &nameLength, sizeof(nameLength));
                memcpy(ptr + sizeof(nameLength), name, nameLength);
                ptr += sizeof(nameLength) + nameLength;
                memcpy(ptr, &typeLength, sizeof(typeLength));
                memcpy(ptr + sizeof(typeLength), type, typeLength);
                entry->fRecordNameAndType.fBufferLength = entry->fRecordNameAndType.fBufferSize = (UInt32)length;
                entry->fRecordAttributeCount = (UInt32)CFDictionaryGetCount(attributes);
                *out = entry;
                result = eDSNoErr;
            } else {
                free(entry);
            }
        }
    }
    free(name);
    free(type);
    CFRelease(record);
    return result;
}

tDirStatus dsCloseAttributeList(tAttributeListRef list)
{
    return closeReference(list, Attributes);
}

tDirStatus dsCloseAttributeValueList(tAttributeValueListRef values)
{
    return closeReference(values, Values);
}

tDirStatus dsDeallocRecordEntry(tDirReference dir, tRecordEntryPtr entry)
{
    if (!entry)
        return eDSNullRecEntryPtr;
    free(entry);
    return eDSNoErr;
}

tDirStatus dsDeallocAttributeEntry(tDirReference dir, tAttributeEntryPtr entry)
{
    if (!entry)
        return eDSNullParameter;
    free(entry);
    return eDSNoErr;
}

tDirStatus dsDeallocAttributeValueEntry(tDirReference dir, tAttributeValueEntryPtr entry)
{
    if (!entry)
        return eDSNullParameter;
    free(entry);
    return eDSNoErr;
}

tDirStatus dsGetAttributeEntry(tDirNodeReference node, tDataBufferPtr buffer,
                               tAttributeListRef list, UInt32 index,
                               tAttributeValueListRef *valuesRef, tAttributeEntryPtr *out)
{
    if (!valuesRef || !out)
        return eDSNullParameter;
    *valuesRef = 0;
    *out = NULL;
    CFDictionaryRef attributes = copyReferencePayload(list, Attributes, node);
    if (!attributes)
        return eDSInvalidReference;

    CFIndex count = CFDictionaryGetCount(attributes);
    tDirStatus status = eDSIndexOutOfRange;
    if (index && index <= count) {
        const void **keys = calloc((size_t)count, sizeof(*keys));
        status = eMemoryAllocError;
        if (keys) {
            CFDictionaryGetKeysAndValues(attributes, keys, NULL);
            CFTypeRef key = keys[index - 1];
            CFTypeRef values = CFDictionaryGetValue(attributes, key);
            char *signature = copyCString(key);
            status = eDSInvalidBuffFormat;
            if (signature && CFGetTypeID(values) == CFArrayGetTypeID()) {
                size_t length = strlen(signature);
                tAttributeEntryPtr entry = calloc(1, sizeof(*entry) + length);
                status = eMemoryAllocError;
                if (entry) {
                    CFIndex valueCount = CFArrayGetCount(values);
                    for (CFIndex i = 0; i < valueCount; ++i) {
                        char *value = copyCString(CFArrayGetValueAtIndex(values, i));
                        if (!value)
                            continue;
                        UInt32 size = (UInt32)strlen(value);
                        free(value);
                        entry->fAttributeDataSize += size;
                        if (size > entry->fAttributeValueMaxSize)
                            entry->fAttributeValueMaxSize = size;
                    }
                    entry->fAttributeValueCount = (UInt32)valueCount;
                    entry->fAttributeSignature.fBufferSize = (UInt32)length;
                    entry->fAttributeSignature.fBufferLength = (UInt32)length;
                    memcpy(entry->fAttributeSignature.fBufferData, signature, length);
                    *valuesRef = addReference(Values, list, Attributes, values);
                    if (*valuesRef) {
                        *out = entry;
                        status = eDSNoErr;
                    } else {
                        free(entry);
                    }
                }
            }
            free(signature);
            free(keys);
        }
    }
    CFRelease(attributes);
    return status;
}

tDirStatus dsGetAttributeValue(tDirNodeReference node, tDataBufferPtr buffer, UInt32 index,
                               tAttributeValueListRef ref, tAttributeValueEntryPtr *out)
{
    if (!out)
        return eDSNullParameter;
    *out = NULL;
    CFArrayRef values = copyReferencePayload(ref, Values, node);
    if (!values)
        return eDSInvalidReference;

    tDirStatus status = eDSIndexOutOfRange;
    if (index && index <= CFArrayGetCount(values)) {
        char *value = copyCString(CFArrayGetValueAtIndex(values, index - 1));
        status = eDSInvalidBuffFormat;
        if (value) {
            size_t length = strlen(value);
            tAttributeValueEntryPtr entry = calloc(1, sizeof(*entry) + length);
            status = eMemoryAllocError;
            if (entry) {
                entry->fAttributeValueID = index;
                entry->fAttributeValueData.fBufferSize = (UInt32)length;
                entry->fAttributeValueData.fBufferLength = (UInt32)length;
                memcpy(entry->fAttributeValueData.fBufferData, value, length);
                *out = entry;
                status = eDSNoErr;
            }
            free(value);
        }
    }
    CFRelease(values);
    return status;
}

static tDirStatus copyRecordField(tRecordEntryPtr entry, bool type, char **out)
{
    if (!out)
        return eDSNullParameter;
    *out = NULL;
    if (!entry)
        return eDSNullRecEntryPtr;

    tDataNodePtr data = &entry->fRecordNameAndType;
    const char *cursor = data->fBufferData;
    size_t remaining = data->fBufferLength;
    if (remaining > data->fBufferSize)
        return eDSCorruptBuffer;
    UInt16 size;
    for (int field = 0; field <= (int)type; ++field) {
        if (remaining < sizeof(size))
            return eDSCorruptRecEntryData;
        memcpy(&size, cursor, sizeof(size));
        cursor += sizeof(size);
        remaining -= sizeof(size);
        if (!size || size > remaining)
            return eDSCorruptRecEntryData;
        if (field != (int)type) {
            cursor += size;
            remaining -= size;
        }
    }
    *out = strndup(cursor, size);
    return *out ? eDSNoErr : eMemoryAllocError;
}

tDirStatus dsGetRecordNameFromEntry(tRecordEntryPtr entry, char **out)
{
    return copyRecordField(entry, false, out);
}

tDirStatus dsGetRecordTypeFromEntry(tRecordEntryPtr entry, char **out)
{
    return copyRecordField(entry, true, out);
}
