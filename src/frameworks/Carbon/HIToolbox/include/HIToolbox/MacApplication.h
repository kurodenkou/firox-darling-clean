#ifndef DARLING_HITOOLBOX_MACAPPLICATION_H
#define DARLING_HITOOLBOX_MACAPPLICATION_H

#include <CarbonCore/TextCommon.h>

#ifdef __cplusplus
extern "C" {
#endif

#if !__LP64__
TextEncoding GetApplicationTextEncoding(void);
#endif

#ifdef __cplusplus
}
#endif

#endif
