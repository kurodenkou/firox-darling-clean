/*
 This file is part of Darling.

 Copyright (C) 2026 Darling Developers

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

/*
 * Format descriptions, block buffers, sample buffers and the host time clock as CF objects.
 */

#include <CoreMedia/CMSync.h>
#include "CMClass.h"
#include <mach/mach_time.h>

/* The host time clock is the only clock: it reads mach_absolute_time and reports it with a large integer
   timescale. GUESS: the documentation gives nanoseconds only as an example ("e.g."), without saying which
   timescale it is; one billion is that example. */
#define kHostClockTimeScale 1000000000

struct OpaqueCMClock {
	CFRuntimeBase base;
};

CM_CLASS(CMClock_, "CMClock")

CFTypeID CMClockGetTypeID(void) { return CMClock_GetTypeID(); }

CMClockRef CMClockGetHostTimeClock(void)
{
	static CMClockRef hostClock;
	static dispatch_once_t once;
	dispatch_once(&once, ^{ hostClock = CM_NEW(CMClockRef, CMClock_, kCFAllocatorSystemDefault); });
	return hostClock;
}

static Boolean hostTimebase(mach_timebase_info_data_t *info)
{
	return mach_timebase_info(info) == KERN_SUCCESS && info->numer != 0 && info->denom != 0;
}

/* a * b / c rounded to the nearest integer, without a 128-bit type (the i386 slice has none). Returns false
   when c is 0 or the result does not fit 64 bits. The host time conversions round to the nearest unit, halves
   away from zero (observed on macOS 26.7.3 and 10.14.4 with positive and, on magnitudes, negative times). */
static Boolean mulDivRounded(uint64_t a, uint64_t b, uint64_t c, uint64_t *result)
{
	if (c == 0)
		return false;
	uint64_t a0 = a & 0xffffffffu, a1 = a >> 32, b0 = b & 0xffffffffu, b1 = b >> 32;
	uint64_t p00 = a0 * b0, p01 = a0 * b1, p10 = a1 * b0, p11 = a1 * b1;
	uint64_t mid = (p00 >> 32) + (p01 & 0xffffffffu) + (p10 & 0xffffffffu);
	uint64_t lo = (p00 & 0xffffffffu) | (mid << 32);
	uint64_t hi = p11 + (p01 >> 32) + (p10 >> 32) + (mid >> 32);

	/* binary long division of hi:lo by c; the running remainder can need a 65th bit */
	uint64_t quotientHigh = 0, quotientLow = 0, remainder = 0;
	for (int bit = 127; bit >= 0; bit--) {
		Boolean carry = (remainder >> 63) != 0;
		remainder = (remainder << 1) | (((bit >= 64 ? hi : lo) >> (bit & 63)) & 1);
		Boolean subtract = carry || remainder >= c;
		if (subtract)
			remainder -= c;
		if (bit >= 64)
			quotientHigh |= (uint64_t)subtract << (bit - 64);
		else
			quotientLow |= (uint64_t)subtract << bit;
	}
	if (quotientHigh != 0)
		return false;
	if (remainder >= c - remainder) {
		if (quotientLow == UINT64_MAX)
			return false;
		quotientLow++;
	}
	*result = quotientLow;
	return true;
}

CMTime CMClockMakeHostTimeFromSystemUnits(uint64_t hostTime)
{
	mach_timebase_info_data_t info;
	uint64_t ns;
	/* GUESS: the documentation does not cover a failing timebase query (mach_timebase_info does not fail in
	   practice); the time is then invalid. */
	if (!hostTimebase(&info))
		return kCMTimeInvalid;
	/* nanoseconds per tick are numer / denom. GUESS: a nanosecond count that needs more than 64 bits is not
	   representable; the documentation does not say what the conversion returns then, so it gives an invalid
	   time. */
	if (!mulDivRounded(hostTime, info.numer, info.denom, &ns))
		return kCMTimeInvalid;
	/* QUIRK: a nanosecond count above INT64_MAX is not rejected: the value wraps to a negative one, as the
	   64-bit value of a CMTime is signed. Observed on macOS 26.7.3 and 10.14.4 (x86_64 and i386) with a 1:1
	   timebase, for UINT64_MAX (value -1) and 2^63 (value INT64_MIN) (tier 2, black-box probe
	   mac-probes/cristim/batch7a/hosttime.c and hosttime2.c).
	   Test: tests/src/coremedia_clock.c, "host time above INT64_MAX wraps (quirk)". */
	return CMTimeMake((int64_t)ns, kHostClockTimeScale);
}

uint64_t CMClockConvertHostTimeToSystemUnits(CMTime hostTime)
{
	mach_timebase_info_data_t info;
	uint64_t ticks;
	/* An invalid, infinite or indefinite time gives 0, and so does a zero timescale, a failing timebase
	   query or ticks that need more than 64 bits (macOS 26.7.3 and 10.14.4 give 0 for the time cases; the
	   other two are GUESS: the documentation does not cover them). */
	if (!hostTimebase(&info) || (hostTime.flags & (kCMTimeFlags_Valid | kCMTimeFlags_ImpliedValueFlagsMask)) != kCMTimeFlags_Valid
			|| hostTime.timescale == 0)
		return 0;
	/* ticks = value / timescale seconds * 1e9 ns/s * denom / numer ticks/ns, on magnitudes, rounded to the
	   nearest tick with halves away from zero (observed for positive and negative times). */
	const Boolean negative = (hostTime.value < 0) != (hostTime.timescale < 0);
	const uint64_t magnitude = hostTime.value < 0 ? 0 - (uint64_t)hostTime.value : (uint64_t)hostTime.value;
	const uint64_t scale = hostTime.timescale < 0 ? 0 - (uint64_t)(int64_t)hostTime.timescale : (uint64_t)hostTime.timescale;
	if (!mulDivRounded(magnitude, 1000000000ull * info.denom, scale * info.numer, &ticks))
		return 0;
	/* QUIRK: a negative time is not rejected: its tick count is negated modulo 2^64 (-5 ns gives
	   2^64 - 5 with a 1:1 timebase), which also covers a negative timescale. Observed on macOS 26.7.3 and
	   10.14.4 (x86_64 and i386) (tier 2, black-box probe mac-probes/cristim/batch7a/hosttime2.c).
	   Test: tests/src/coremedia_clock.c, "negative host time wraps (quirk)". */
	return negative ? 0 - ticks : ticks;
}

CMTime CMClockGetTime(CMClockRef clock)
{
	/* GUESS: the documentation does not say what a NULL or foreign clock gives; an invalid time. */
	if (clock == NULL || CFGetTypeID(clock) != CMClock_GetTypeID())
		return kCMTimeInvalid;
	return CMClockMakeHostTimeFromSystemUnits(mach_absolute_time());
}

OSStatus CMClockGetAnchorTime(CMClockRef clock, CMTime *clockTimeOut, CMTime *referenceClockTimeOut)
{
	/* The clock must be given, and be a clock; both outputs are optional. Observed on macOS 26.7.3 and 10.14.4
	   (tests/src/coremedia_clock_invalidate.c): NULL is MissingRequiredParameter, a non-clock InvalidParameter,
	   and a NULL output is simply not written. */
	if (clock == NULL)
		return kCMClockError_MissingRequiredParameter;
	if (CFGetTypeID(clock) != CMClock_GetTypeID())
		return kCMClockError_InvalidParameter;
	CMTime now = CMClockMakeHostTimeFromSystemUnits(mach_absolute_time());
	if (!CMTIME_IS_VALID(now))
		return kCMClockError_UnsupportedOperation;
	/* The host time clock is its own reference clock: both outputs are the same reading (observed on macOS
	   26.7.3 and 10.14.4, tests/src/coremedia_clock_invalidate.c). */
	if (clockTimeOut != NULL)
		*clockTimeOut = now;
	if (referenceClockTimeOut != NULL)
		*referenceClockTimeOut = now;
	return noErr;
}

Boolean CMClockMightDrift(CMClockRef clock, CMClockRef otherClock)
{
	/* QUIRK: true whenever the two arguments are not the same object, whatever they are (a CFString passed
	   as the second clock gives true), false for the same object. The host time clock is the only clock, so
	   it never drifts against itself. Evidence: black-box observation on macOS 26.7.3 and 10.14.4, tier 2
	   (a clock against itself 0, against another object 1, NULL against NULL 0; NULL against a clock crashes
	   there and is true here). Test: tests/src/coremedia_clock_invalidate.c, clock_might_drift_other_object. */
	return clock != otherClock;
}

void CMClockInvalidate(CMClockRef clock)
{
	/* The documentation says that invalidating makes a clock fail from then on, and that only the owner of a
	   clock should do it. The host time clock is a singleton with no client owner, and macOS crashes when it
	   is invalidated (observed on 26.7.3 and 10.14.4), so there is no behaviour to follow; the call is ignored
	   here, because every timebase in the process depends on that clock. NULL and other objects are ignored on
	   macOS too. */
	(void)clock;
}
