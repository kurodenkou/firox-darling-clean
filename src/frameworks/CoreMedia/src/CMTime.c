/*
 This file is part of Darling.

 Copyright (C) 2019 Lubos Dolezel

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

#include <CoreMedia/CMTime.h>
#include <math.h>

CMTime CMTimeMakeWithEpoch(CMTimeValue value, CMTimeScale timescale, CMTimeEpoch epoch)
{
    if (timescale <= 0)
        return kCMTimeInvalid;
    return (CMTime){value, timescale, kCMTimeFlags_Valid, epoch};
}

CMTime CMTimeMake(CMTimeValue value, CMTimeScale timescale)
{
    return CMTimeMakeWithEpoch(value, timescale, 0);
}

CMTime CMTimeMakeWithSeconds(double seconds, CMTimeScale preferredTimescale)
{
    if (isnan(seconds) || preferredTimescale <= 0)
        return kCMTimeInvalid;
    if (isinf(seconds))
        return seconds > 0 ? kCMTimePositiveInfinity : kCMTimeNegativeInfinity;
    long double ticks = (long double)seconds * preferredTimescale;
    long double rounded = roundl(ticks);
    if (rounded >= 0x1p63L || rounded < -0x1p63L)
        return seconds > 0 ? kCMTimePositiveInfinity : kCMTimeNegativeInfinity;
    CMTime result = CMTimeMake((CMTimeValue)rounded, preferredTimescale);
    if (ticks != rounded)
        result.flags |= kCMTimeFlags_HasBeenRounded;
    return result;
}

double CMTimeGetSeconds(CMTime time)
{
    if (!(time.flags & kCMTimeFlags_Valid))
        return NAN;
    if (time.flags & kCMTimeFlags_PositiveInfinity)
        return INFINITY;
    if (time.flags & kCMTimeFlags_NegativeInfinity)
        return -INFINITY;
    if ((time.flags & kCMTimeFlags_Indefinite) || time.timescale <= 0)
        return NAN;
    return (double)time.value / time.timescale;
}

const CMTime kCMTimeInvalid = {
    .value = 0,
    .timescale = 0,
    .flags = 0,
    .epoch = 0
};

const CMTime kCMTimeIndefinite = {
    .value = 0,
    .timescale = 0,
    .flags = kCMTimeFlags_Valid | kCMTimeFlags_Indefinite,
    .epoch = 0
};

const CMTime kCMTimePositiveInfinity = {
    .value = 0,
    .timescale = 0,
    .flags = kCMTimeFlags_Valid | kCMTimeFlags_PositiveInfinity,
    .epoch = 0
};

const CMTime kCMTimeNegativeInfinity = {
    .value = 0,
    .timescale = 0,
    .flags = kCMTimeFlags_Valid | kCMTimeFlags_NegativeInfinity,
    .epoch = 0
};

const CMTime kCMTimeZero = {
    .value = 0,
    .timescale = 1,
    .flags = kCMTimeFlags_Valid,
    .epoch = 0
};
