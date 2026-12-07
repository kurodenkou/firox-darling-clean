#ifndef __AE_DATAMODEL_H__
#define __AE_DATAMODEL_H__

#ifndef __CARBONCORE__
#include <CarbonCore/CarbonCore.h>
#endif

#include <Availability.h>

typedef SInt32 AESendMode;

typedef ResType DescType;

enum {
    typeNull = 'null',
    typeAppleEvent = 'aevt',
    typeType = 'type',
    typeSInt16 = 'shor',
    typeSInt32 = 'long',
    typeWildCard = '****',
    typeProcessSerialNumber = 'psn ',
    typeKernelProcessID = 'kpid',
};
typedef FourCharCode                    AEKeyword;

#if OPAQUE_TOOLBOX_STRUCTS
typedef struct OpaqueAEDataStorageType* AEDataStorageType;
#else
typedef Ptr AEDataStorageType;
#endif

typedef AEDataStorageType* AEDataStorage;

struct AEDesc {
	DescType            descriptorType;
	AEDataStorage       dataHandle;
};

typedef struct AEDesc                   AEDesc;
typedef AEDesc *                        AEDescPtr;

typedef AEDesc AEAddressDesc;

struct AEKeyDesc {
	AEKeyword           descKey;
	AEDesc              descContent;
};
typedef struct AEKeyDesc                AEKeyDesc;

typedef AEDesc                          AEDescList;
typedef AEDescList                      AERecord;
typedef AEDesc                          AEAddressDesc;
typedef AERecord                        AppleEvent;
typedef AppleEvent *                    AppleEventPtr;
typedef SInt16                          AEReturnID;
typedef SInt32                          AETransactionID;
typedef FourCharCode                    AEEventClass;
typedef FourCharCode                    AEEventID;
typedef SInt8                           AEArrayType;

enum {
    keyAddressAttr = 'addr',
    keyEventClassAttr = 'evcl',
    keyEventIDAttr = 'evid',
    keyReturnIDAttr = 'rtid',
    keyTransactionIDAttr = 'tran',
    keyDirectObject = '----',
    keyErrorNumber = 'errn',
    kAutoGenerateReturnID = -1,
    kAnyTransactionID = 0,
};

typedef OSErr (*AEEventHandlerProcPtr)(
	const AppleEvent* theAppleEvent,
	AppleEvent* reply,
	SRefCon handlerRefcon
);
typedef AEEventHandlerProcPtr           AEEventHandlerUPP;

#ifdef __cplusplus
extern "C" {
#endif

OSErr AECreateDesc(DescType typeCode, const void *dataPtr, Size dataSize, AEDesc *result);
OSErr AEDisposeDesc(AEDesc *theAEDesc);
Size AEGetDescDataSize(const AEDesc *theAEDesc);
OSErr AEGetDescData(const AEDesc *theAEDesc, void *dataPtr, Size maximumSize);
OSErr AEDuplicateDesc(const AEDesc *source, AEDesc *result);
OSErr AECreateAppleEvent(AEEventClass eventClass, AEEventID eventID, const AEAddressDesc *target,
                         AEReturnID returnID, AETransactionID transactionID, AppleEvent *result);
OSErr AEPutAttributeDesc(AppleEvent *event, AEKeyword keyword, const AEDesc *value);
OSErr AEGetAttributeDesc(const AppleEvent *event, AEKeyword keyword, DescType desiredType, AEDesc *result);
OSErr AEPutParamDesc(AppleEvent *event, AEKeyword keyword, const AEDesc *value);
OSErr AEGetParamDesc(const AppleEvent *event, AEKeyword keyword, DescType desiredType, AEDesc *result);
OSErr AEDeleteParam(AppleEvent *event, AEKeyword keyword);

#ifdef __cplusplus
}
#endif

#endif
