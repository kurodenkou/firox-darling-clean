#include <HIToolbox/TextInputSources.h>
#include <CoreFoundation/CFDictionary.h>
#include <CoreFoundation/CFData.h>
#include <CoreFoundation/CFNumber.h>
#include <os/lock.h>
#import <AppKit/NSDisplay.h>

static os_unfair_lock g_keyboardLock = OS_UNFAIR_LOCK_INIT;
static int g_lastKeyboardLayoutId = -1;
static TISInputSourceRef g_lastKeyboardLayout = NULL;

const CFStringRef kTISPropertyInputSourceLanguages = CFSTR("TISPropertyInputSourceLanguages");
const CFStringRef kTISPropertyLocalizedName = CFSTR("TISPropertyLocalizedName");

static bool layoutSupportsASCII(const UCKeyboardLayout* layout)
{
	const auto* bytes = reinterpret_cast<const UInt8*>(layout);
	const auto* index = reinterpret_cast<const UCKeyToCharTableIndex*>(
		bytes + layout->keyboardTypeList[0].keyToCharTableIndexOffset);
	bool letters[26] = {};
	bool digits[10] = {};
	for (UInt32 table = 0; table < index->keyToCharTableCount; ++table)
	{
		const auto* keys = reinterpret_cast<const UCKeyOutput*>(bytes + index->keyToCharTableOffsets[table]);
		for (UInt16 key = 0; key < index->keyToCharTableSize; ++key)
		{
			const auto character = keys[key];
			if (character >= 'a' && character <= 'z')
				letters[character - 'a'] = true;
			else if (character >= 'A' && character <= 'Z')
				letters[character - 'A'] = true;
			else if (character >= '0' && character <= '9')
				digits[character - '0'] = true;
		}
	}
	for (bool available : letters)
		if (!available)
			return false;
	for (bool available : digits)
		if (!available)
			return false;
	return true;
}

TISInputSourceRef TISCopyCurrentKeyboardInputSource(void)
{
	return TISCopyCurrentKeyboardLayoutInputSource();
}

TISInputSourceRef TISCopyCurrentKeyboardLayoutInputSource(void)
{
	NSDisplay* display = [NSClassFromString(@"NSDisplay") currentDisplay];
	if (!display)
		return NULL;
	const int curLayoutId = [display keyboardLayoutId];

	if (g_lastKeyboardLayoutId != -1 && g_lastKeyboardLayout != NULL)
	{
		os_unfair_lock_lock(&g_keyboardLock);
		if (curLayoutId == g_lastKeyboardLayoutId)
		{
			TISInputSourceRef rv = (TISInputSourceRef) CFRetain((CFDictionaryRef) g_lastKeyboardLayout);
			os_unfair_lock_unlock(&g_keyboardLock);
			return rv;
		}
		os_unfair_lock_unlock(&g_keyboardLock);
	}

	uint32_t length;
	UCKeyboardLayout* layout = [display keyboardLayout: &length];
	if (!layout)
		return NULL;

	CFBooleanRef asciiCapable = layoutSupportsASCII(layout) ? kCFBooleanTrue : kCFBooleanFalse;
	CFDataRef data = CFDataCreate(NULL, (UInt8*) layout, length);
	free(layout);

	NSString *name, *fullName;
	[display keyboardLayoutName: &name fullName:&fullName];

	const void* keys[] = { kTISPropertyUnicodeKeyLayoutData, kTISPropertyLocalizedName, kTISPropertyInputSourceLanguages, kTISPropertyInputSourceIsASCIICapable };
	const void* values[] = { data, fullName, @[name], asciiCapable };
	CFDictionaryRef dict = CFDictionaryCreate(NULL, keys, values, sizeof(keys) / sizeof(keys[0]), &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);

	CFRelease(data);

	os_unfair_lock_lock(&g_keyboardLock);

	if (g_lastKeyboardLayout)
		CFRelease(g_lastKeyboardLayout);

	g_lastKeyboardLayout = (TISInputSourceRef) CFRetain(dict);
	g_lastKeyboardLayoutId = curLayoutId;

	os_unfair_lock_unlock(&g_keyboardLock);

	return (TISInputSourceRef) dict;
}

void* TISGetInputSourceProperty(TISInputSourceRef inputSourceRef, CFStringRef key)
{
	return inputSourceRef && key ? (void*) CFDictionaryGetValue((CFDictionaryRef)inputSourceRef, key) : NULL;
}

TISInputSourceRef TISCopyCurrentASCIICapableKeyboardLayoutInputSource(void)
{
	TISInputSourceRef source = TISCopyCurrentKeyboardLayoutInputSource();
	if (TISGetInputSourceProperty(source, kTISPropertyInputSourceIsASCIICapable) == kCFBooleanTrue)
		return source;
	if (source)
		CFRelease((CFDictionaryRef)source);
	return NULL;
}
