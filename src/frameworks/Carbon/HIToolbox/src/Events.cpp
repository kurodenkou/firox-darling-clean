#include <HIToolbox/Events.h>

UInt8 LMGetKbdType(void)
{
	return 0;
}

Boolean IsSecureEventInputEnabled(void)
{
	// Darling does not provide a secure event input mode.
	return false;
}
