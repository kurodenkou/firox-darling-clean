/*
This file is part of Darling.

Copyright (C) 2020 Lubos Dolezel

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

#include <CarbonCore/MacErrors.h>
#include <cstring>
#include <iostream>
#include "UserBreak.h"

void SysError(short errorCode)
{
	std::cerr << "SysError(" << errorCode << ") was called!\n";
	doUserBreak();
}

namespace {
constexpr struct {
	OSStatus code;
	const char* name;
	const char* description;
} statusMessages[] = {
	{noErr, "noErr", "No error"},
	{paramErr, "paramErr", "Invalid parameter"},
	{unimpErr, "unimpErr", "Operation not implemented"},
	{dskFulErr, "dskFulErr", "Disk is full"},
	{nsvErr, "nsvErr", "Volume does not exist"},
	{ioErr, "ioErr", "Input/output error"},
	{fnfErr, "fnfErr", "File not found"},
	{wPrErr, "wPrErr", "Volume is write-protected"},
	{fBsyErr, "fBsyErr", "File or operation is busy"},
	{dupFNErr, "dupFNErr", "An item with this name already exists"},
	{permErr, "permErr", "Permission denied"},
	{userCanceledErr, "userCanceledErr", "Operation cancelled"},
	{errFSBadInfoBitmap, "errFSBadInfoBitmap", "Invalid catalog information bitmap"},
};
}

const char* GetMacOSStatusErrorString(OSStatus error)
{
	for (const auto& message : statusMessages)
		if (message.code == error)
			return message.name;
	return "Unknown error";
}

const char* GetMacOSStatusCommentString(OSStatus error)
{
	for (const auto& message : statusMessages)
		if (message.code == error)
			return message.description;
	if (error >= kPOSIXErrorEPERM && error <= kPOSIXErrorEOPNOTSUPP)
		return std::strerror(error - 100000);
	return "Unknown error";
}
