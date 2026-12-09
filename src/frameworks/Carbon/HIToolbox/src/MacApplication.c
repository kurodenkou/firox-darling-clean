#include <HIToolbox/MacApplication.h>

#if !__LP64__
#include <CoreFoundation/CFBundlePriv.h>

TextEncoding GetApplicationTextEncoding(void)
{
    CFStringEncoding encoding;
    // A null localization selects the main bundle's preferred localization.
    CFBundleGetLocalizationInfoForLocalization(NULL, NULL, NULL, NULL, &encoding);
    return encoding;
}
#endif
