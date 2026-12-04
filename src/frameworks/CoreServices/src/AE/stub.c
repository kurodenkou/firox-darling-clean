#include <AE/AE.h>
#include <CarbonCore/MacErrors.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct DescriptorStorage {
    // The public handle points to this first member.
    AEDataStorageType data;
    Size size;
    unsigned char bytes[];
};

static int verbose = 0;
__attribute__((constructor)) static void initme(void) {
    verbose = getenv("STUB_VERBOSE") != NULL;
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
    if (verbose) puts("STUB: AEInstallEventHandler called");
    return noErr;
}
