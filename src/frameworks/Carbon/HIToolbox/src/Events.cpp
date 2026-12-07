#include <HIToolbox/Events.h>
#include <CoreGraphics/CoreGraphicsPrivate.h>
#include <CoreFoundation/CFByteOrder.h>

void GetKeys(KeyMap theKeys)
{
	if (!theKeys)
		return;
	uint32_t keyMap[8];
	_CGEventSourceCopyKeyMap(kCGEventSourceStateCombinedSessionState, keyMap);
	for (unsigned int word = 0; word < sizeof(KeyMap) / sizeof(UInt32); word++)
		theKeys[word] = CFSwapInt32HostToBig(keyMap[word]);
}

UInt8 LMGetKbdType(void)
{
	return 0;
}

Boolean IsSecureEventInputEnabled(void)
{
	// Darling does not provide a secure event input mode.
	return false;
}
