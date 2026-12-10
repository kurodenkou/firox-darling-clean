/*
This file is part of Darling.

Copyright (C) 2017 Lubos Dolezel

Darling is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

Darling is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Darling.  If not, see <http://www.gnu.org/licenses/>.
*/

#include <CarbonCore/TextCommon.h>
#include <CarbonCore/MacErrors.h>
#include <CarbonCore/MacLocales.h>
#include <CoreFoundation/CFLocale.h>
#include <CoreFoundation/CFPriv.h>

extern "C" SInt32 GetScriptManagerVariable(SInt16 selector)
{
	constexpr SInt16 systemScript = 18;
	constexpr SInt16 regionCode = 40;
	if (selector != systemScript && selector != regionCode)
		return -1;

	ScriptCode script = 0;
	RegionCode region = 0;
	CFLocaleRef locale = CFLocaleCopyCurrent();
	CFLocaleGetLanguageRegionEncodingForLocaleIdentifier(CFLocaleGetIdentifier(locale),
		nullptr, &region, &script, nullptr);
	CFRelease(locale);
	return selector == systemScript ? script : region;
}

extern "C" OSStatus UpgradeScriptInfoToTextEncoding(ScriptCode script, LangCode language,
	RegionCode region, ConstStr255Param font, TextEncoding* encoding)
{
	if (!encoding || font || (script == kTextScriptDontCare &&
		language == kTextLanguageDontCare && region == kTextRegionDontCare))
		return paramErr;

	if (script == -1)
		script = GetScriptManagerVariable(18);
	const bool useCurrentLocale = language == kTextLanguageDontCare && region == kTextRegionDontCare;
	CFStringRef identifier = CFLocaleCreateCanonicalLocaleIdentifierFromScriptManagerCodes(nullptr,
		language == kTextLanguageDontCare ? -1 : language,
		region == kTextRegionDontCare ? -1 : region);
	CFLocaleRef current = nullptr;
	if (useCurrentLocale)
	{
		current = CFLocaleCopyCurrent();
		identifier = CFLocaleGetIdentifier(current);
	}
	ScriptCode localeScript;
	CFStringEncoding localeEncoding;
	const bool known = identifier && CFLocaleGetLanguageRegionEncodingForLocaleIdentifier(
		identifier, nullptr, nullptr, &localeScript, &localeEncoding);
	if (current)
		CFRelease(current);
	else if (identifier)
		CFRelease(identifier);

	if (known && (script == kTextScriptDontCare || script == localeScript))
		*encoding = localeEncoding;
	else if (script >= 0 && script <= 32 && useCurrentLocale)
		*encoding = script;
	else
		return paramErr;
	return noErr;
}

TextEncoding CreateTextEncoding(TextEncodingBase encodingBase, TextEncodingVariant encodingVariant, TextEncodingFormat encodingFormat)
{
	TextEncoding rv = encodingBase & 0xff;
	rv |= (encodingVariant << 8) & 0xff00;
	rv |= (encodingFormat << 16) & 0xff0000;
	return rv;
}



