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
#include "ResourcesImpl.h"
#include <stdexcept>
#include <sys/mman.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/xattr.h>
#include <memory>
#include <cerrno>
#include <sys/stat.h>

// File format documentation:
// https://developer.apple.com/library/archive/documentation/mac/MoreToolbox/MoreToolbox-99.html

namespace
{
constexpr UInt32 appleDoubleMagic = 0x00051607;
constexpr UInt32 appleDoubleVersion = 0x00020000;
constexpr UInt32 appleDoubleResourceEntry = 2;
constexpr size_t appleDoubleHeaderSize = 26;
constexpr size_t appleDoubleEntrySize = 12;

// Resource files use big-endian offsets regardless of the host byte order.
void storeBE(uint8_t* destination, uint32_t value, size_t width)
{
	while (width)
	{
		destination[--width] = value & 0xff;
		value >>= 8;
	}
}

UInt32 readBE(const uint8_t* source, size_t width)
{
	UInt32 value = 0;
	for (size_t i = 0; i < width; ++i)
		value = (value << 8) | source[i];
	return value;
}

std::string appleDoublePath(const std::string& path)
{
	const size_t filename = path.rfind('/') + 1;
	return path.substr(0, filename) + "._" + path.substr(filename);
}

bool readAt(int fd, off_t offset, uint8_t* buffer, size_t size)
{
	while (size)
	{
		ssize_t count = pread(fd, buffer, size, offset);
		if (count < 0 && errno == EINTR)
			continue;
		if (count <= 0)
			return false;
		buffer += count;
		offset += count;
		size -= count;
	}
	return true;
}

bool readAppleDoubleResource(const std::string& path, std::vector<uint8_t>& data)
{
	int fd = open(appleDoublePath(path).c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
	if (fd < 0)
		return false;

	uint8_t header[appleDoubleHeaderSize];
	struct stat info;
	bool found = false;
	if (fstat(fd, &info) == 0 && S_ISREG(info.st_mode) && readAt(fd, 0, header, sizeof(header))
		&& readBE(header, 4) == appleDoubleMagic && readBE(header + 4, 4) == appleDoubleVersion)
	{
		const auto entries = readBE(header + 24, 2);
		for (UInt32 i = 0; i < entries; ++i)
		{
			uint8_t entry[appleDoubleEntrySize];
			if (!readAt(fd, appleDoubleHeaderSize + i * appleDoubleEntrySize, entry, sizeof(entry)))
				break;
			if (readBE(entry, 4) != appleDoubleResourceEntry)
				continue;
			const auto offset = readBE(entry + 4, 4);
			const auto length = readBE(entry + 8, 4);
			if (offset < appleDoubleHeaderSize + entries * appleDoubleEntrySize
				|| offset > info.st_size || length > info.st_size - offset)
				break;
			data.resize(length);
			found = readAt(fd, offset, data.data(), data.size());
			break;
		}
	}
	close(fd);
	return found;
}

bool writeAll(int fd, const uint8_t* data, size_t remaining)
{
	while (remaining)
	{
		ssize_t written = write(fd, data, remaining);
		if (written < 0 && errno == EINTR)
			continue;
		if (written <= 0)
			return false;
		data += written;
		remaining -= written;
	}
	return true;
}

// Linux xattrs cannot hold large forks. Store them in a standard AppleDouble file.
OSErr writeAppleDoubleResource(const std::string& path, const std::vector<uint8_t>& data)
{
	const std::string sidecar = appleDoublePath(path);
	std::string temporary = sidecar + ".XXXXXX";
	std::vector<uint8_t> existing;
	int previous = open(sidecar.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
	if (previous >= 0)
	{
		struct stat info;
		if (fstat(previous, &info) || !S_ISREG(info.st_mode) || info.st_size < appleDoubleHeaderSize
			|| info.st_size > UINT32_MAX - data.size())
		{
			close(previous);
			return ioErr;
		}
		existing.resize(info.st_size);
		const bool read = readAt(previous, 0, existing.data(), existing.size());
		close(previous);
		if (!read || readBE(existing.data(), 4) != appleDoubleMagic
			|| readBE(existing.data() + 4, 4) != appleDoubleVersion)
			return ioErr;
	}
	else if (errno != ENOENT)
		return ioErr;

	if (existing.empty())
	{
		existing.resize(appleDoubleHeaderSize + appleDoubleEntrySize);
		storeBE(existing.data(), appleDoubleMagic, 4);
		storeBE(existing.data() + 4, appleDoubleVersion, 4);
		storeBE(existing.data() + 24, 1, 2);
		storeBE(existing.data() + appleDoubleHeaderSize, appleDoubleResourceEntry, 4);
	}
	const auto entries = readBE(existing.data() + 24, 2);
	const size_t tableEnd = appleDoubleHeaderSize + entries * appleDoubleEntrySize;
	if (existing.size() < tableEnd)
		return ioErr;
	auto entry = existing.data() + appleDoubleHeaderSize;
	for (; entry < existing.data() + tableEnd; entry += appleDoubleEntrySize)
	{
		if (readBE(entry, 4) == appleDoubleResourceEntry)
			break;
	}
	if (entry == existing.data() + tableEnd)
	{
		if (entries == UINT16_MAX)
			return ioErr;
		existing.insert(existing.begin() + tableEnd, appleDoubleEntrySize, 0);
		for (size_t i = appleDoubleHeaderSize; i < tableEnd; i += appleDoubleEntrySize)
		{
			const auto offset = readBE(existing.data() + i + 4, 4);
			if (offset < tableEnd || offset > existing.size() - appleDoubleEntrySize)
				return ioErr;
			storeBE(existing.data() + i + 4, offset + appleDoubleEntrySize, 4);
		}
		storeBE(existing.data() + 24, entries + 1, 2);
		entry = existing.data() + tableEnd;
		storeBE(entry, appleDoubleResourceEntry, 4);
	}

	const bool onlyResource = readBE(existing.data() + 24, 2) == 1;
	const auto resourceOffset = onlyResource ? appleDoubleHeaderSize + appleDoubleEntrySize : existing.size();
	if (onlyResource)
		existing.resize(resourceOffset);
	storeBE(existing.data() + (entry - existing.data()) + 4, resourceOffset, 4);
	storeBE(existing.data() + (entry - existing.data()) + 8, data.size(), 4);
	int fd = mkstemp(temporary.data());
	if (fd < 0)
		return ioErr;
	bool written = writeAll(fd, existing.data(), existing.size())
		&& writeAll(fd, data.data(), data.size());
	if (close(fd) || !written || rename(temporary.c_str(), sidecar.c_str()))
	{
		unlink(temporary.c_str());
		return ioErr;
	}
	return noErr;
}
}

// All is big endian!
struct ResourcesHeader
{
	uint32_t resourceDataOffset;
	uint32_t resourceMapOffset;
	uint32_t resourceDataLength;
	uint32_t resourceMapLength;
};

struct ResourceMapHeader
{
	ResourcesHeader _copy;
	uint32_t _handleNextMap;
	uint16_t _fileRefNumber;
	ResFileAttributes attributes;
	uint16_t typeListOffset; // from this
	uint16_t nameListOffset; // from this
	uint16_t numOfTypesMinusOne;
};

struct ResourceType
{
	uint32_t resourceType;
	uint16_t numOfThisTypeMinusOne;
	uint16_t referenceListOffset; // from this
};

struct ReferenceListItem
{
	ResID resourceID;
	uint16_t resourceNameListOffset;
	// Since this bitfield values have full byte sized values,
	// order change for BE/LE is not needed.
	uint32_t attributes : 8;
	uint32_t resourceDataOffset : 24;
	uint32_t _handle;
};

// Resource data is prefixed with a 4-byte length
// Resource name is prefixed with a 1-byte length

bool Resources::m_createHandles = true;

Resources::Resources(const char* file, SInt8 openMode, bool resourceFork)
: m_file(file), m_openMode(openMode), m_resourceFork(resourceFork)
{
	if (openMode != fsWrPerm)
	{
		// Load existing resources
		loadResources();
	}
}

void Resources::loadResources()
{
	if (!m_resourceFork)
	{
		int fd = ::open(m_file.c_str(), O_RDONLY);
		if (fd == -1)
			throw OSErr(fnfErr);

		off_t size = ::lseek(fd, 0, SEEK_END);

		if (size == 0)
		{
			::close(fd);
			throw OSErr(eofErr);
		}

		void* map = mmap(NULL, size, PROT_READ, MAP_PRIVATE, fd, 0);
		::close(fd);

		if (map == MAP_FAILED)
			throw OSErr(fnfErr);

		try
		{
			loadResources(static_cast<uint8_t*>(map), size);
			::munmap(map, size);
		}
		catch(...)
		{
			::munmap(map, size);
			throw;
		}
	}
	else
	{
		std::vector<uint8_t> data;
		if (readAppleDoubleResource(m_file, data))
		{
			loadResources(data.data(), data.size());
			return;
		}
		ssize_t length = ::getxattr(m_file.c_str(), "com.apple.ResourceFork", nullptr, 0, 0, 0);
		if (length < 0)
			throw OSErr(eofErr);

		data.resize(length);
		length = ::getxattr(m_file.c_str(), "com.apple.ResourceFork", data.data(), data.size(), 0, 0);
		if (length < 0)
			throw OSErr(eofErr);
		loadResources(data.data(), length);
	}
}

Resources::ResourceData::ResourceData(ResourceData&& that)
{
	id = that.id;
	name = std::move(that.name);
	dataBacking = std::move(that.dataBacking);
	attributes = that.attributes;
	data = that.data;
	parent = that.parent;
	that.data = nullptr;
}

Resources::ResourceData::ResourceData(Handle inData)
{
	this->data = inData;
	dataChanged();
}

Resources::ResourceData::~ResourceData()
{
	if (data)
		DisposeHandle(data);
}

Handle Resources::ResourceData::getHandle()
{
	if (!data)
	{
		PtrToHand(dataBacking.data(), &data, dataBacking.size());
		parent->m_handleMap.insert({ data, this });
	}
	return data;
}

void Resources::ResourceData::releaseHandle(bool freeMemory)
{
	if (data)
	{
		if (freeMemory)
			DisposeHandle(data);
		parent->m_handleMap.erase(data);
		data = nullptr;
	}
}

void Resources::ResourceData::dataChanged()
{
	if (data)
		dataBacking.assign(*data, *data + GetHandleSize(data));
}

#ifdef __LITTLE_ENDIAN__
#	define SWAP(x) x = _bswap(x)
#	define SWAP3(x) x = _bswap24(x)

static inline uint16_t _bswap(uint16_t v) { return __builtin_bswap16(v); }
static inline int16_t _bswap(int16_t v) { return __builtin_bswap16(v); }
static inline uint32_t _bswap(uint32_t v) { return __builtin_bswap32(v); }

static inline uint32_t _bswap24(uint32_t v)
{
	uint32_t rv = (v >> 16) & 0xff;
	rv |= v & 0xff00;
	rv |= (v << 16) & 0xff0000;
	return rv;
}

#else
#	define SWAP(x)
#	define SWAP3(x)
#endif

void Resources::loadResources(const uint8_t* mem, size_t length)
{
	m_resourceTypes.clear();
	m_attributes = 0;

	if (length < sizeof(ResourcesHeader))
		throw OSErr(eofErr);

	ResourcesHeader header;
	memcpy(&header, mem, sizeof(header));

	SWAP(header.resourceDataOffset);
	SWAP(header.resourceMapOffset);
	SWAP(header.resourceDataLength);
	SWAP(header.resourceMapLength);

	if (header.resourceDataOffset > length || header.resourceDataLength > length - header.resourceDataOffset
		|| header.resourceMapOffset > length || header.resourceMapLength > length - header.resourceMapOffset
		|| header.resourceMapLength < 30)
	{
		throw OSErr(eofErr);
	}

	ResourceMapHeader resourceMapHeader{};
	memcpy(&resourceMapHeader, mem + header.resourceMapOffset, 30);
	SWAP(resourceMapHeader.attributes);
	SWAP(resourceMapHeader.typeListOffset);
	SWAP(resourceMapHeader.nameListOffset);
	SWAP(resourceMapHeader.numOfTypesMinusOne);

	m_attributes = resourceMapHeader.attributes;
	if (resourceMapHeader.typeListOffset + 2u > header.resourceMapLength
		|| resourceMapHeader.nameListOffset > header.resourceMapLength)
		throw OSErr(mapReadErr);

	// NOTE: +2 here is not documented, but is needed!
	if (resourceMapHeader.numOfTypesMinusOne == 0xffff)
		return;
	const ResourceType* t = reinterpret_cast<const ResourceType*>(mem + header.resourceMapOffset + resourceMapHeader.typeListOffset + 2);
	if (static_cast<size_t>(resourceMapHeader.numOfTypesMinusOne + 1) * sizeof(ResourceType)
		> header.resourceMapLength - resourceMapHeader.typeListOffset - 2)
		throw OSErr(mapReadErr);
	for (int i = 0; i <= resourceMapHeader.numOfTypesMinusOne; i++, t++)
	{
		ResourceType type;
		memcpy(&type, t, sizeof(type));

		SWAP(type.resourceType);
		SWAP(type.numOfThisTypeMinusOne);
		SWAP(type.referenceListOffset);

		const size_t referenceOffset = resourceMapHeader.typeListOffset + type.referenceListOffset;
		if (referenceOffset > header.resourceMapLength || type.numOfThisTypeMinusOne == UINT16_MAX
			|| static_cast<size_t>(type.numOfThisTypeMinusOne + 1) * sizeof(ReferenceListItem)
				> header.resourceMapLength - referenceOffset)
			throw OSErr(mapReadErr);
		const uint8_t* reference = mem + header.resourceMapOffset + referenceOffset;

		ResourceTypeData resourceTypeData;
		resourceTypeData.type = type.resourceType;

		for (int j = 0; j <= type.numOfThisTypeMinusOne; j++, reference += sizeof(ReferenceListItem))
		{
			ReferenceListItem refListItem;
			memcpy(&refListItem, reference, sizeof(refListItem));
			ResourceData res;

			SWAP(refListItem.resourceID);
			SWAP(refListItem.resourceNameListOffset);
			SWAP3(refListItem.resourceDataOffset);
			
			if (refListItem.resourceNameListOffset != 0xffff)
			{
				const size_t offset = resourceMapHeader.nameListOffset + refListItem.resourceNameListOffset;
				if (offset >= header.resourceMapLength)
					throw OSErr(mapReadErr);
				const uint8_t* pascalName = mem + header.resourceMapOffset + offset;
				if (*pascalName > header.resourceMapLength - offset - 1)
					throw OSErr(mapReadErr);
				res.name.assign(reinterpret_cast<const char*>(pascalName + 1), *pascalName);
			}

			if (refListItem.resourceDataOffset != 0xffffff)
			{
				const size_t offset = refListItem.resourceDataOffset;
				if (offset > header.resourceDataLength || header.resourceDataLength - offset < 4)
					throw OSErr(mapReadErr);
				const uint8_t* dataHeader = mem + header.resourceDataOffset + offset;
				uint32_t dataLength;
				memcpy(&dataLength, dataHeader, sizeof(dataLength));
				SWAP(dataLength);
				if (dataLength > header.resourceDataLength - offset - 4)
					throw OSErr(mapReadErr);

				res.dataBacking.assign(dataHeader + 4, dataHeader + 4 + dataLength);
			}

			res.id = refListItem.resourceID;
			res.attributes = refListItem.attributes;
			res.type = resourceTypeData.type;
			res.parent = this;

			resourceTypeData.resources.emplace_back(std::make_unique<ResourceData>(std::move(res)));

			ResourceData* d = resourceTypeData.resources.back().get();
			resourceTypeData.idMap.insert({ d->id, d });
			resourceTypeData.nameMap.insert({ d->name, d });

			if (m_createHandles)
				d->getHandle();
		}

		m_resourceTypes.insert({ type.resourceType, std::move(resourceTypeData) });
	}
}

void Resources::setCreateHandles(bool create)
{
	m_createHandles = create;
}

void Resources::add(ResType type, ResID id, const char* name, Handle data)
{
	auto itType = m_resourceTypes.find(type);
	if (itType == m_resourceTypes.end())
	{
		itType = m_resourceTypes.insert({ type, ResourceTypeData{ type } }).first;
	}

	ResourceData rd(data);

	rd.id = id;
	rd.type = type;
	rd.name = name;
	rd.attributes = 0;
	rd.parent = this;

	itType->second.resources.push_back(std::make_unique<ResourceData>(std::move(rd)));

	ResourceData* rdPtr = itType->second.resources.back().get();
	itType->second.idMap.insert({ id, rdPtr });
	itType->second.nameMap.insert({ name, rdPtr });
	m_handleMap.insert({ data, rdPtr });
	markDirty();
}

void Resources::remove(Handle data)
{
	auto it = m_handleMap.find(data);
	if (it == m_handleMap.end())
		return;

	auto itType = m_resourceTypes.find(it->second->type);
	if (itType == m_resourceTypes.end())
		return;

	ResourceData* resource = it->second;
	itType->second.idMap.erase(resource->id);
	itType->second.nameMap.erase(it->second->name);
	m_handleMap.erase(data);

	auto& resources = itType->second.resources;
	for (size_t i = 0; i < resources.size(); i++)
	{
		if (resources[i].get() == resource)
		{
			resources.erase(resources.begin() + i);
			if (resources.empty())
				m_resourceTypes.erase(itType);
			markDirty();
			break;
		}
	}
}

Resources::ResourceData* Resources::dataByHandle(Handle h)
{
	auto it = m_handleMap.find(h);
	if (it == m_handleMap.end())
		return nullptr;
	return it->second;
}

OSErr Resources::save(int xattrFlags)
{
	if (m_openMode == fsRdPerm)
		return wPrErr;

	constexpr size_t headerSize = 256;
	constexpr size_t typeListOffset = 28;
	constexpr size_t typeEntrySize = 8;
	constexpr size_t referenceSize = 12;
	const size_t typeCount = m_resourceTypes.size();
	const size_t referencesStart = typeListOffset + 2 + typeEntrySize * typeCount;
	size_t nameListOffset = referencesStart;
	for (const auto& [type, entries] : m_resourceTypes)
		nameListOffset += referenceSize * entries.resources.size();
	if (nameListOffset > UINT16_MAX)
		return mapReadErr;

	std::vector<uint8_t> file(headerSize);
	std::vector<uint8_t> map(nameListOffset);
	storeBE(map.data() + 22, m_attributes, 2);
	storeBE(map.data() + 24, typeListOffset, 2);
	storeBE(map.data() + 26, nameListOffset, 2);
	storeBE(map.data() + typeListOffset, static_cast<uint16_t>(typeCount - 1), 2);

	size_t typeOffset = typeListOffset + 2;
	size_t referenceOffset = referencesStart;
	for (const auto& [type, entries] : m_resourceTypes)
	{
		storeBE(map.data() + typeOffset, type, 4);
		storeBE(map.data() + typeOffset + 4, entries.resources.size() - 1, 2);
		storeBE(map.data() + typeOffset + 6, referenceOffset - typeListOffset, 2);
		typeOffset += typeEntrySize;
		for (const auto& entry : entries.resources)
		{
			const size_t dataOffset = file.size() - headerSize;
			const size_t dataLength = entry->dataBacking.size();
			const size_t nameOffset = map.size() - nameListOffset;
			if (dataOffset >= 0xffffff || dataLength > UINT32_MAX - file.size() - map.size() - 4
				|| nameOffset >= UINT16_MAX || entry->name.size() > UINT8_MAX)
				return mapReadErr;

			auto* reference = map.data() + referenceOffset;
			storeBE(reference, static_cast<uint16_t>(entry->id), 2);
			storeBE(reference + 2, entry->name.empty() ? UINT16_MAX : nameOffset, 2);
			reference[4] = entry->attributes & ~resChanged;
			storeBE(reference + 5, dataOffset, 3);
			referenceOffset += referenceSize;

			if (!entry->name.empty())
			{
				map.push_back(entry->name.size());
				map.insert(map.end(), entry->name.begin(), entry->name.end());
			}

			const size_t lengthOffset = file.size();
			file.resize(lengthOffset + 4);
			storeBE(file.data() + lengthOffset, dataLength, 4);
			file.insert(file.end(), entry->dataBacking.begin(), entry->dataBacking.end());
		}
	}
	storeBE(file.data(), headerSize, 4);
	storeBE(file.data() + 4, file.size(), 4);
	storeBE(file.data() + 8, file.size() - headerSize, 4);
	storeBE(file.data() + 12, map.size(), 4);
	memcpy(map.data(), file.data(), 16);
	file.insert(file.end(), map.begin(), map.end());

	if (m_resourceFork)
	{
		std::vector<uint8_t> existing;
		const bool hasSidecarFork = readAppleDoubleResource(m_file, existing);
		if (hasSidecarFork && (xattrFlags & XATTR_CREATE))
			return errFSForkExists;

		if (hasSidecarFork || setxattr(m_file.c_str(), "com.apple.ResourceFork", file.data(), file.size(), 0, xattrFlags))
		{
			if (!hasSidecarFork && errno == EEXIST)
				return errFSForkExists;
			if (!hasSidecarFork && errno != E2BIG && errno != ENOSPC && errno != ERANGE)
				return ioErr;
			OSErr error = writeAppleDoubleResource(m_file, file);
			if (error != noErr)
				return error;
		}
	}
	else
	{
		int fd = open(m_file.c_str(), O_WRONLY);
		if (fd < 0)
			return ioErr;

		size_t offset = 0;
		while (offset < file.size())
		{
			ssize_t written = write(fd, file.data() + offset, file.size() - offset);
			if (written < 0 && errno == EINTR)
				continue;
			if (written <= 0)
				break;
			offset += written;
		}
		bool complete = offset == file.size() && ftruncate(fd, file.size()) == 0;
		if (close(fd) != 0 || !complete)
			return ioErr;
	}

	m_dirty = false;
	return noErr;
}
