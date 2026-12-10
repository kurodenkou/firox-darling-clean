/*
This file is part of Darling.

Copyright (C) 2012-2020 Lubos Dolezel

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

#include <CoreServices/FileManager.h>
#include <CoreFoundation/CFPriv.h>
#include <CoreFoundation/CFRuntime.h>
#include <atomic>
#include <pthread.h>
#include <limits.h>
#include <cstdlib>
#include <string>
#include <cstring>
#include <sys/stat.h>
#include <sys/file.h>
#include <sys/statvfs.h>
#include <sys/xattr.h>
#include <sys/types.h>
#include <unistd.h>
#include <algorithm>
#include <memory>
#include <new>
#include <copyfile.h>
#include <errno.h>
#include <iconv.h>
#include <alloca.h>
#include <libgen.h>
#include <sstream>
#include <fstream>
#include <map>
#include <mutex>
#include <regex.h>
#include <fcntl.h>
#include <vector>
#include <CarbonCore/DateTimeUtils.h>
#include <CarbonCore/MacMemory.h>
#include <errno.h>
#include <darling/emulation/linux_premigration/ext/file_handle.h>

#define STUB() // TODO

// Is the current user member of the specified group?
static bool hasgid(gid_t gid);

OSStatus FSPathMakeRef(const uint8_t* path, FSRef* fsref, Boolean* isDirectory)
{
	return FSPathMakeRefWithOptions(path, kFSPathMakeRefDoNotFollowLeafSymlink, fsref, isDirectory); 
}

OSStatus FSPathMakeRefWithOptions(const uint8_t* path, long options, FSRef* fsref, Boolean* isDirectory)
{
	if (!path || !fsref)
		return paramErr;

	int flags = 1;
	if (options & kFSPathMakeRefDoNotFollowLeafSymlink)
		flags = 0;

	int err = sys_name_to_handle((const char*) path, (RefData*) fsref, flags);
	if (err != 0)
		return fnfErr;

	if (isDirectory)
	{
		struct stat st;

		if (options & kFSPathMakeRefDoNotFollowLeafSymlink)
			err = lstat((const char*) path, &st);
		else
			err = stat((const char*) path, &st);

		if (err == 0)
			*isDirectory = S_ISDIR(st.st_mode);
		else
			*isDirectory = 0;
	}

	return noErr; 
}

bool FSRefMakePath(const FSRef* fsref, std::string& out)
{
	char name[4096];
	int ret = sys_handle_to_name((RefData*) fsref, name);
	if (ret != 0)
		return false;

	out = name;
	return true;
}

static bool childPath(const FSRef* parent, UniCharCount length, const UniChar* name, std::string& out)
{
	std::string dir;
	CFStringRef str;
	std::unique_ptr<char[]> buf;
	size_t bufsize;
	Boolean success;
	
	if (!FSRefMakePath(parent, dir))
		return false;
	
	out = dir;
	if (out.back() != '/')
		out += '/';
	
	str = CFStringCreateWithCharacters(NULL, name, length);
	if (!str)
		return false;
	bufsize = CFStringGetLength(str)*4+1;
	buf.reset(new char[bufsize]);
	
	success = CFStringGetCString(str, buf.get(), bufsize, kCFStringEncodingUTF8);
	CFRelease(str);
	
	if (success)
	{
		out += buf.get();
		return true;
	}
	else
		return false;
}

bool FSRefParamMakePath(const FSRefParam* param, std::string& out)
{
	return childPath(param->ref, param->nameLength, param->name, out);
}

OSStatus FSDeleteObject(const FSRef* fsref)
{
	std::string path;
	if (FSRefMakePath(fsref, path))
	{
		if (::unlink(path.c_str()) == -1)
			return makeOSStatus(errno);
		return noErr;
	}
	return fnfErr;
}

static OSStatus copyObjectPaths(const FSRef* source, const FSRef* destDir, CFStringRef destName,
	std::string& from, std::string& dest)
{
	if (!source || !destDir)
		return paramErr;
	if (!FSRefMakePath(source, from) || !FSRefMakePath(destDir, dest))
		return fnfErr;

	if (dest.empty() || dest.back() != '/')
		dest += '/';
	if (destName != NULL)
	{
		CFIndex size = CFStringGetMaximumSizeForEncoding(CFStringGetLength(destName), kCFStringEncodingUTF8) + 1;
		std::unique_ptr<char[]> name(new char[size]);
		if (!CFStringGetCString(destName, name.get(), size, kCFStringEncodingUTF8))
			return paramErr;
		dest += name.get();
	}
	else
	{
		std::string base = from;
		while (base.size() > 1 && base.back() == '/')
			base.pop_back();
		dest += base.substr(base.rfind('/') + 1);
	}

	return noErr;
}

static OSStatus copyObject(const std::string& from, const std::string& dest,
	copyfile_state_t state, FSRef* target, bool overwrite = false)
{
	const copyfile_flags_t mode = overwrite ? COPYFILE_NOFOLLOW_DST : COPYFILE_EXCL;
	if (copyfile(from.c_str(), dest.c_str(), state,
			COPYFILE_ALL | COPYFILE_RECURSIVE | COPYFILE_NOFOLLOW_SRC | mode) != 0)
		return errno == EEXIST ? dupFNErr : makeOSStatus(errno);
	if (target != NULL)
		return FSPathMakeRef((const uint8_t*) dest.c_str(), target, NULL);
	return noErr;
}

OSStatus FSCopyObjectSync(const FSRef* source, const FSRef* destDir, CFStringRef destName, FSRef* target, OptionBits options)
{
	std::string from, dest;
	const OSStatus status = copyObjectPaths(source, destDir, destName, from, dest);
	return status ? status : copyObject(from, dest, nullptr, target);
}

struct FileOperationState
{
	std::mutex mutex;
	CFRunLoopRef runLoop = nullptr;
	CFStringRef mode = nullptr;
	std::atomic<bool> cancelled{false};
	bool running = false;

	~FileOperationState()
	{
		if (runLoop)
			CFRelease(runLoop);
		if (mode)
			CFRelease(mode);
	}
};

struct __FSFileOperation
{
	CFRuntimeBase base;
	FileOperationState* state;
};

static void finalizeFileOperation(CFTypeRef object)
{
	delete static_cast<const __FSFileOperation*>(object)->state;
}

CFTypeID FSFileOperationGetTypeID(void)
{
	static const CFRuntimeClass runtimeClass = {
		0, "FSFileOperation", nullptr, nullptr, finalizeFileOperation
	};
	static const CFTypeID type = _CFRuntimeRegisterClass(&runtimeClass);
	return type;
}

FSFileOperationRef FSFileOperationCreate(CFAllocatorRef allocator)
{
	auto operation = const_cast<__FSFileOperation*>(static_cast<const __FSFileOperation*>(
		_CFRuntimeCreateInstance(allocator, FSFileOperationGetTypeID(),
			sizeof(__FSFileOperation) - sizeof(CFRuntimeBase), nullptr)));
	if (operation)
		operation->state = new FileOperationState;
	return operation;
}

OSStatus FSFileOperationScheduleWithRunLoop(FSFileOperationRef operation, CFRunLoopRef runLoop, CFStringRef mode)
{
	if (!operation || !runLoop || !mode)
		return paramErr;
	auto& state = *operation->state;
	std::lock_guard<std::mutex> lock(state.mutex);
	if (state.runLoop)
		return state.runLoop == runLoop && CFEqual(state.mode, mode) ? noErr : fBsyErr;
	CFRetain(runLoop);
	state.runLoop = runLoop;
	state.mode = static_cast<CFStringRef>(CFRetain(mode));
	return noErr;
}

OSStatus FSFileOperationUnscheduleFromRunLoop(FSFileOperationRef operation, CFRunLoopRef runLoop, CFStringRef mode)
{
	if (!operation || !runLoop || !mode)
		return paramErr;
	auto& state = *operation->state;
	std::lock_guard<std::mutex> lock(state.mutex);
	if (state.runLoop != runLoop || !CFEqual(state.mode, mode))
		return paramErr;
	CFRelease(state.runLoop);
	CFRelease(state.mode);
	state.runLoop = nullptr;
	state.mode = nullptr;
	return noErr;
}

OSStatus FSFileOperationCancel(FSFileOperationRef operation)
{
	if (!operation)
		return paramErr;
	std::lock_guard<std::mutex> lock(operation->state->mutex);
	if (!operation->state->running)
		return paramErr;
	operation->state->cancelled = true;
	return noErr;
}

struct CopyJob
{
	FSFileOperationRef operation;
	std::string from, dest;
	FSRef source, target = {};
	FSFileOperationStatusProcPtr callback;
	OptionBits flags;
	const void* contextInfo = nullptr;
	CFAllocatorReleaseCallBack releaseContext = nullptr;

	~CopyJob()
	{
		if (releaseContext && contextInfo)
			releaseContext(contextInfo);
		CFRelease(operation);
	}
};

static void deliverCopyStatus(std::shared_ptr<CopyJob> job, FSFileOperationStage stage, OSStatus status)
{
	auto& state = *job->operation->state;
	std::lock_guard<std::mutex> lock(state.mutex);
	if (!job->callback || !state.runLoop)
		return;
	CFRunLoopPerformBlock(state.runLoop, state.mode, ^{
		CFDictionaryRef details = CFDictionaryCreate(nullptr, nullptr, nullptr, 0,
			&kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
		const FSRef* item = stage == kFSOperationStageComplete && !status ? &job->target : &job->source;
		job->callback(job->operation, item, stage, status, details, const_cast<void*>(job->contextInfo));
		CFRelease(details);
	});
	CFRunLoopWakeUp(state.runLoop);
}

static int copyOperationProgress(int, int, copyfile_state_t, const char*, const char*, void* context)
{
	return static_cast<FileOperationState*>(context)->cancelled ? COPYFILE_QUIT : COPYFILE_CONTINUE;
}

static void* runCopyOperation(void* context)
{
	std::unique_ptr<std::shared_ptr<CopyJob>> owner(static_cast<std::shared_ptr<CopyJob>*>(context));
	const auto& job = *owner;
	auto& state = *job->operation->state;
	if (!(job->flags & kFSFileOperationSkipPreflight))
		deliverCopyStatus(job, kFSOperationStagePreflighting, noErr);
	auto copyState = copyfile_state_alloc();
	OSStatus status = makeOSStatus(ENOMEM);
	if (copyState)
	{
		copyfile_state_set(copyState, COPYFILE_STATE_STATUS_CB, reinterpret_cast<const void*>(copyOperationProgress));
		copyfile_state_set(copyState, COPYFILE_STATE_STATUS_CTX, &state);
		deliverCopyStatus(job, kFSOperationStageRunning, noErr);
		status = state.cancelled ? userCanceledErr : copyObject(job->from, job->dest, copyState, &job->target,
			job->flags & kFSFileOperationOverwrite);
		copyfile_state_free(copyState);
	}
	{
		std::lock_guard<std::mutex> lock(state.mutex);
		if (status && state.cancelled)
			status = userCanceledErr;
		state.running = false;
	}
	deliverCopyStatus(job, kFSOperationStageComplete, status);
	return nullptr;
}

OSStatus FSCopyObjectAsync(FSFileOperationRef operation, const FSRef* source, const FSRef* destDir,
	CFStringRef destName, OptionBits flags, FSFileOperationStatusProcPtr callback,
	CFTimeInterval statusChangeInterval, FSFileOperationClientContext* context)
{
	if (!operation || !source || !destDir || (context && context->version != 0))
		return paramErr;
	auto job = std::make_shared<CopyJob>();
	job->operation = operation;
	CFRetain(operation);
	const OSStatus status = copyObjectPaths(source, destDir, destName, job->from, job->dest);
	if (status)
		return status;
	job->source = *source;
	job->callback = callback;
	job->flags = flags;
	if (context)
	{
		job->contextInfo = context->retain && context->info ? context->retain(context->info) : context->info;
		job->releaseContext = context->release;
	}

	auto& state = *operation->state;
	std::lock_guard<std::mutex> lock(state.mutex);
	if (state.running)
		return fBsyErr;
	if (callback && !state.runLoop)
		return paramErr;
	state.cancelled = false;
	state.running = true;
	auto* argument = new std::shared_ptr<CopyJob>(job);
	pthread_t thread;
	const int error = pthread_create(&thread, nullptr, runCopyOperation, argument);
	if (error)
	{
		state.running = false;
		delete argument;
		return makeOSStatus(error);
	}
	pthread_detach(thread);
	return noErr;
}


OSStatus FSRefMakePath(const FSRef* fsref, uint8_t* path, uint32_t maxSize)
{
	std::string rpath;

	if (!fsref || !path || !maxSize)
		return paramErr;

	if (!FSRefMakePath(fsref, rpath))
		return fnfErr;

	strncpy((char*) path, rpath.c_str(), maxSize);
	path[maxSize-1] = 0;

	return noErr;
}

OSErr FSCompareFSRefs(const FSRef* first, const FSRef* second)
{
	if (!first || !second)
		return paramErr;

	RefData left, right;
	memcpy(&left, first, sizeof(left));
	memcpy(&right, second, sizeof(right));
	if (left.mount_id != right.mount_id)
		return diffVolErr;

	// Resolve path-based references through libsystem_kernel.
	constexpr int savedMountID = -100;
	if (left.mount_id == savedMountID)
	{
		if (left.index < 0 || right.index < 0)
			return errFSBadFSRef;
		char leftPath[4096], rightPath[4096];
		if (sys_handle_to_name(&left, leftPath) || sys_handle_to_name(&right, rightPath))
			return fnfErr;
		struct stat leftInfo, rightInfo;
		if (lstat(leftPath, &leftInfo) || lstat(rightPath, &rightInfo))
			return fnfErr;
		if (leftInfo.st_dev != rightInfo.st_dev)
			return diffVolErr;
		return leftInfo.st_ino == rightInfo.st_ino ? noErr : errFSRefsDifferent;
	}

	constexpr size_t maxHandleBytes = sizeof(RefData) - offsetof(RefData, fh.f_handle);
	if (left.mount_id <= 0 || left.fh.handle_bytes == 0 || right.fh.handle_bytes == 0 ||
		left.fh.handle_bytes > maxHandleBytes || right.fh.handle_bytes > maxHandleBytes)
		return errFSBadFSRef;
	if (left.fh.handle_type != right.fh.handle_type || left.fh.handle_bytes != right.fh.handle_bytes ||
		memcmp(left.fh.f_handle, right.fh.f_handle, left.fh.handle_bytes))
		return errFSRefsDifferent;
	return noErr;
}

namespace {
constexpr UInt16 catalogNodeLocked = 1;
constexpr UInt16 catalogNodeDirectory = 4;

OSErr catalogWriteError(int error)
{
	switch (error)
	{
		case EACCES:
		case EPERM:
			return permErr;
		case ENOENT:
			return fnfErr;
		case EROFS:
			return wPrErr;
		case ENOSPC:
			return dskFulErr;
		case ENOTSUP:
			return unimpErr;
		default:
			return ioErr;
	}
}

struct CatalogVolume
{
	dev_t device;
	int caseSensitive;
	std::string path;
};

std::mutex catalogVolumesMutex;
std::vector<CatalogVolume> catalogVolumes;

int volumeCaseSensitivity(std::string path, dev_t device)
{
	const long supported = pathconf(path.c_str(), _PC_CASE_SENSITIVE);
	if (supported == 0 || supported == 1)
		return supported;

	// A case-altered lookup of an existing entry works on read-only volumes.
	while (path.size() > 1)
	{
		const size_t separator = path.rfind('/');
		const std::string parent = separator == 0 ? "/" : path.substr(0, separator);
		struct stat entry, parentInfo;
		if (lstat(path.c_str(), &entry) || stat(parent.c_str(), &parentInfo) ||
			entry.st_dev != device || parentInfo.st_dev != device)
			break;

		const size_t letter = path.find_first_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ", separator + 1);
		if (letter != std::string::npos)
		{
			std::string alternate = path;
			alternate[letter] ^= 0x20;
			struct stat other;
			if (lstat(alternate.c_str(), &other) == 0)
				return entry.st_dev != other.st_dev || entry.st_ino != other.st_ino;
			if (errno == ENOENT)
				return 1;
		}
		path = parent;
	}
	// The root has no basename. Probe existing entries on the same volume.
	if (path == "/")
	{
		DIR* root = opendir(path.c_str());
		if (!root)
			return -1;
		int result = -1;
		while (const dirent* entry = readdir(root))
		{
			std::string candidate = path + entry->d_name;
			const size_t letter = candidate.find_first_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ");
			if (letter == std::string::npos)
				continue;
			struct stat original, alternate;
			if (lstat(candidate.c_str(), &original) || original.st_dev != device)
				continue;
			candidate[letter] ^= 0x20;
			if (lstat(candidate.c_str(), &alternate) == 0)
				result = original.st_dev != alternate.st_dev || original.st_ino != alternate.st_ino;
			else if (errno == ENOENT)
				result = 1;
			if (result != -1)
				break;
		}
		closedir(root);
		return result;
	}
	return -1;
}

FSVolumeRefNum catalogVolumeRef(const std::string& path, dev_t device)
{
	std::lock_guard<std::mutex> lock(catalogVolumesMutex);
	auto found = std::find_if(catalogVolumes.begin(), catalogVolumes.end(),
		[device](const CatalogVolume& volume) { return volume.device == device; });
	if (found != catalogVolumes.end())
	{
		if (found->caseSensitive == -1)
			found->caseSensitive = volumeCaseSensitivity(path, device);
		return -(found - catalogVolumes.begin() + 1);
	}
	if (catalogVolumes.size() == INT16_MAX)
		return 0;
	catalogVolumes.push_back({device, volumeCaseSensitivity(path, device), path});
	return -static_cast<FSVolumeRefNum>(catalogVolumes.size());
}
}

OSStatus FSGetVolumeParms(FSVolumeRefNum volume, GetVolParmsInfoBuffer* buffer, UInt32 bufferSize)
{
	if (!buffer || bufferSize < sizeof(buffer->vMVersion))
		return paramErr;

	if (volume == 0)
	{
		char path[PATH_MAX];
		struct stat info;
		if (!getcwd(path, sizeof(path)) || stat(path, &info))
			return makeOSStatus(errno);
		volume = catalogVolumeRef(path, info.st_dev);
	}

	GetVolParmsInfoBuffer result = {};
	{
		std::lock_guard<std::mutex> lock(catalogVolumesMutex);
		const int index = -static_cast<int>(volume) - 1;
		if (index < 0 || static_cast<size_t>(index) >= catalogVolumes.size())
			return nsvErr;
		const int caseSensitive = catalogVolumes[index].caseSensitive;
		result.vMVersion = caseSensitive < 0 ? 2 : 3;
		if (caseSensitive == 1)
			result.vMExtendedAttributes = 1 << 22; // bIsCaseSensitive
	}
	memcpy(buffer, &result, std::min<size_t>(bufferSize, sizeof(result)));
	return noErr;
}

OSErr FSGetVolumeInfo(FSVolumeRefNum volume, ItemCount volumeIndex, FSVolumeRefNum* actualVolume,
	FSVolumeInfoBitmap whichInfo, FSVolumeInfo* info, HFSUniStr255* volumeName, FSRef* rootDirectory)
{
	constexpr FSVolumeInfoBitmap supported = kFSVolInfoFlags | kFSVolInfoSizes;
	if (whichInfo & ~supported)
		return errFSBadInfoBitmap;
	if (volumeIndex || volumeName || rootDirectory)
		return unimpErr;

	CatalogVolume entry;
	{
		std::lock_guard<std::mutex> lock(catalogVolumesMutex);
		const int index = -static_cast<int>(volume) - 1;
		if (index < 0 || static_cast<size_t>(index) >= catalogVolumes.size())
			return nsvErr;
		entry = catalogVolumes[index];
	}
	if (info && whichInfo)
	{
		struct stat pathInfo;
		if (stat(entry.path.c_str(), &pathInfo) || pathInfo.st_dev != entry.device)
			return nsvErr;
		struct statvfs stats;
		if (statvfs(entry.path.c_str(), &stats))
			return catalogWriteError(errno);
		if (whichInfo & kFSVolInfoFlags)
			info->flags = (stats.f_flag & ST_RDONLY) ? kFSVolFlagSoftwareLockedMask : 0;
		if (whichInfo & kFSVolInfoSizes)
		{
			info->totalBytes = static_cast<UInt64>(stats.f_blocks) * stats.f_frsize;
			info->freeBytes = static_cast<UInt64>(stats.f_bfree) * stats.f_frsize;
		}
	}
	if (actualVolume)
		*actualVolume = volume;
	return noErr;
}

#pragma pack(push, 2)
struct HIOParam
{
	void* qLink;
	SInt16 qType;
	SInt16 ioTrap;
	void* ioCmdAddr;
	void* ioCompletion;
	volatile OSErr ioResult;
	const unsigned char* ioNamePtr;
	SInt16 ioVRefNum;
	SInt16 ioRefNum;
	SInt8 ioVersNum;
	SInt8 ioPermssn;
	void* ioMisc;
	GetVolParmsInfoBuffer* ioBuffer;
	SInt32 ioReqCount;
	SInt32 ioActCount;
};
#pragma pack(pop)

extern "C" OSErr PBHGetVolParmsSync(HIOParam* params)
{
	if (!params)
		return paramErr;

	params->ioActCount = 0;
	OSErr result = paramErr;
	if (params->ioNamePtr)
		result = nsvErr;
	else if (params->ioReqCount >= 0)
	{
		result = FSGetVolumeParms(params->ioVRefNum, params->ioBuffer, params->ioReqCount);
		if (result == noErr)
			params->ioActCount = std::min<size_t>(params->ioReqCount, sizeof(GetVolParmsInfoBuffer));
	}
	params->ioResult = result;
	return result;
}

OSErr FSSetCatalogInfo(const FSRef* ref, FSCatalogInfoBitmap infoBits, const FSCatalogInfo* info)
{
	if (!ref || (infoBits && !info))
		return paramErr;
	constexpr FSCatalogInfoBitmap supported = kFSCatInfoNodeFlags | kFSCatInfoPermissions |
		kFSCatInfoSetOwnership | kFSCatInfoTextEncoding | kFSCatInfoCreateDate |
		kFSCatInfoContentMod | kFSCatInfoAttrMod | kFSCatInfoAccessDate | kFSCatInfoBackupDate |
		kFSCatInfoFinderInfo | kFSCatInfoFinderXInfo;
	if (infoBits & ~supported)
		return errFSBadInfoBitmap;

	std::string path;
	if (!FSRefMakePath(ref, path))
		return fnfErr;

	if (infoBits & (kFSCatInfoAccessDate | kFSCatInfoContentMod))
	{
		struct timespec times[2] = {{0, UTIME_OMIT}, {0, UTIME_OMIT}};
		const UTCDateTime dates[] = {info->accessDate, info->contentModDate};
		const FSCatalogInfoBitmap timeBits[] = {kFSCatInfoAccessDate, kFSCatInfoContentMod};
		for (int index = 0; index < 2; ++index)
		{
			if (!(infoBits & timeBits[index]))
				continue;
			const auto& date = dates[index];
			const int64_t seconds = (static_cast<int64_t>(date.highSeconds) << 32 | date.lowSeconds) - UNIX_OFFSET;
			times[index].tv_sec = static_cast<time_t>(seconds);
			if (times[index].tv_sec != seconds)
				return paramErr;
			times[index].tv_nsec = static_cast<long>(date.fraction) * 1000000000LL / 65536;
		}
		if (utimensat(AT_FDCWD, path.c_str(), times, 0))
			return catalogWriteError(errno);
	}

	const struct {
		FSCatalogInfoBitmap bit;
		const char* attribute;
		const void* value;
		size_t size;
	} metadata[] = {
		{kFSCatInfoTextEncoding, "org.darling.catalog.text-encoding", &info->textEncodingHint, sizeof(info->textEncodingHint)},
		{kFSCatInfoCreateDate, "org.darling.catalog.creation-date", &info->createDate, sizeof(info->createDate)},
		{kFSCatInfoAttrMod, "org.darling.catalog.attribute-date", &info->attributeModDate, sizeof(info->attributeModDate)},
		{kFSCatInfoBackupDate, "org.darling.catalog.backup-date", &info->backupDate, sizeof(info->backupDate)},
	};
	for (const auto& field : metadata)
	{
		if ((infoBits & field.bit) && setxattr(path.c_str(), field.attribute, field.value, field.size, 0, 0))
			return catalogWriteError(errno);
	}
	if (infoBits & (kFSCatInfoFinderInfo | kFSCatInfoFinderXInfo))
	{
		UInt8 finderInfo[32] = {};
		getxattr(path.c_str(), "com.apple.FinderInfo", finderInfo, sizeof(finderInfo), 0, 0);
		if (infoBits & kFSCatInfoFinderInfo)
			memcpy(finderInfo, info->finderInfo, sizeof(info->finderInfo));
		if (infoBits & kFSCatInfoFinderXInfo)
			memcpy(finderInfo + 16, info->extFinderInfo, sizeof(info->extFinderInfo));
		if (setxattr(path.c_str(), "com.apple.FinderInfo", finderInfo, sizeof(finderInfo), 0, 0))
			return catalogWriteError(errno);
	}

	if (infoBits & kFSCatInfoNodeFlags)
	{
		struct stat current;
		if (stat(path.c_str(), &current))
			return catalogWriteError(errno);
		const auto updated = (current.st_flags & ~UF_IMMUTABLE) |
			((info->nodeFlags & catalogNodeLocked) ? UF_IMMUTABLE : 0);
		if (updated != current.st_flags && chflags(path.c_str(), updated))
			return catalogWriteError(errno);
	}
	if ((infoBits & kFSCatInfoSetOwnership) &&
		chown(path.c_str(), info->fsPermissionInfo.userID, info->fsPermissionInfo.groupID))
		return catalogWriteError(errno);
	if ((infoBits & kFSCatInfoPermissions) &&
		chmod(path.c_str(), info->fsPermissionInfo.mode & 07777))
		return catalogWriteError(errno);
	return noErr;
}

OSStatus FSGetCatalogInfo(const FSRef* ref, uint32_t infoBits, FSCatalogInfo* infoOut, HFSUniStr255* nameOut, FSSpecPtr fsspec, FSRef* parentDir)
{
	std::string path;

	if (!FSRefMakePath(ref, path))
		return fnfErr;

	if (nameOut)
	{
		const size_t slash = path.find_last_of('/');
		const char* name = path.size() == 1 || slash == std::string::npos
			? path.c_str() : path.c_str() + slash + 1;
		CFStringRef cfstr = CFStringCreateWithCString(nullptr, name, kCFStringEncodingUTF8);
		if (!cfstr)
			return bdNamErr;
		nameOut->length = std::min<CFIndex>(CFStringGetLength(cfstr), 255);
		CFStringGetCharacters(cfstr, CFRangeMake(0, nameOut->length), nameOut->unicode);
		CFRelease(cfstr);
	}

	if (parentDir)
	{
		/*
		memcpy(parentDir, ref, sizeof(FSRef));
		ino_t* last = std::find(parentDir->inodes, parentDir->inodes+FSRef_MAX_DEPTH, 0);

		if (last != parentDir->inodes)
			*(last-1) = 0;
		*/
		// TODO
	}

	if (infoOut && infoBits != kFSCatInfoNone)
	{
		struct stat st;

		memset(infoOut, 0, sizeof(*infoOut));

		if (::stat(path.c_str(), &st) != 0)
			return makeOSStatus(errno);

		if (infoBits & kFSCatInfoVolume)
		{
			infoOut->volume = catalogVolumeRef(path, st.st_dev);
			if (!infoOut->volume)
				return nsvErr;
		}

		if (infoBits & kFSCatInfoNodeFlags)
		{
			if (S_ISDIR(st.st_mode))
				infoOut->nodeFlags |= catalogNodeDirectory;
			if (st.st_flags & UF_IMMUTABLE)
				infoOut->nodeFlags |= catalogNodeLocked;
		}
	
		if (infoBits & kFSCatInfoNodeID)
			infoOut->nodeID = static_cast<UInt32>(st.st_ino);

		if (infoBits & kFSCatInfoDataSizes)
		{
			infoOut->dataLogicalSize = st.st_size;
			infoOut->dataPhysicalSize = st.st_blocks*512;
		}
		
		int uaccess;
		
		if (st.st_uid == getuid())
			uaccess = st.st_mode & 0700;
		else if (hasgid(st.st_gid))
			uaccess = st.st_mode & 070;
		else
			uaccess = st.st_mode & 07;

		if (infoBits & kFSCatInfoPermissions)
		{
			const uid_t uid = getuid();

			infoOut->fsPermissionInfo.userID = st.st_uid;
			infoOut->fsPermissionInfo.groupID = st.st_gid;
			infoOut->fsPermissionInfo.mode = st.st_mode & 07777;
			infoOut->fsPermissionInfo.userAccess = uaccess;
		}

		if (infoBits & kFSCatInfoUserPrivs)
		{
			if (!(uaccess & 2))
				infoOut->userPrivileges |= 0x4; // kioACUserNoMakeChangesMask
			if (getuid() != st.st_uid)
				infoOut->userPrivileges |= 0x80; // kioACUserNotOwnerMask
		}
		if (infoBits & kFSCatInfoCreateDate)
		{
			infoOut->createDate = Darling::time_tToUTC(st.st_ctime);
			getxattr(path.c_str(), "org.darling.catalog.creation-date", &infoOut->createDate, sizeof(infoOut->createDate), 0, 0);
		}
		if (infoBits & kFSCatInfoContentMod)
			infoOut->contentModDate = Darling::time_tToUTC(st.st_mtime);
		if (infoBits & kFSCatInfoAttrMod)
		{
			infoOut->attributeModDate = Darling::time_tToUTC(st.st_ctime);
			getxattr(path.c_str(), "org.darling.catalog.attribute-date", &infoOut->attributeModDate, sizeof(infoOut->attributeModDate), 0, 0);
		}
		if (infoBits & kFSCatInfoBackupDate)
			getxattr(path.c_str(), "org.darling.catalog.backup-date", &infoOut->backupDate, sizeof(infoOut->backupDate), 0, 0);
		if (infoBits & kFSCatInfoTextEncoding)
			getxattr(path.c_str(), "org.darling.catalog.text-encoding", &infoOut->textEncodingHint, sizeof(infoOut->textEncodingHint), 0, 0);
		if (infoBits & (kFSCatInfoFinderInfo | kFSCatInfoFinderXInfo))
		{
			UInt8 finderInfo[32];
			if (getxattr(path.c_str(), "com.apple.FinderInfo", finderInfo, sizeof(finderInfo), 0, 0) == sizeof(finderInfo))
			{
				if (infoBits & kFSCatInfoFinderInfo)
					memcpy(infoOut->finderInfo, finderInfo, sizeof(infoOut->finderInfo));
				if (infoBits & kFSCatInfoFinderXInfo)
					memcpy(infoOut->extFinderInfo, finderInfo + 16, sizeof(infoOut->extFinderInfo));
			}
		}
		if (infoBits & kFSCatInfoAccessDate)
			infoOut->accessDate = Darling::time_tToUTC(st.st_atime);
	}

	return noErr;
}

bool hasgid(gid_t gid)
{
	gid_t* gids;
	int count;

	if (getegid() == gid)
		return true;

	while (true)
	{
		count = getgroups(0, nullptr);
		if (count == -1 && errno == EINVAL)
			continue;

		gids = (gid_t*) alloca(sizeof(gid_t)*count);
		if (getgroups(count, gids) != count)
		{
			count = 0;
			break;
		}
	}

	return std::find(gids, gids+count, gid) != (gids+count);
}

static std::string getUserDirsConfigPath()
{
	std::stringstream ss;
	const char *home, *config;
	
	config = getenv("XDG_CONFIG_HOME");
	
	if (!config)
	{
		home = getenv("HOME");
		if (!home)
			return std::string();
	
		ss << home << "/.config";
	}
	else
		ss << config;
	ss << "user-dirs.dirs";
	
	return ss.str();
}

static std::string extractXDGValue(const char* home, const std::string& line)
{
	regmatch_t matches[2];
	static regex_t regexp = []() -> regex_t {
		regex_t re;
		regcomp(&re, "=\"([^\"]+)\"", REG_EXTENDED);
		return re;
	}();
	
	if (regexec(&regexp, line.c_str(), 2, matches, 0) == 0)
	{
		std::string value = line.substr(matches[1].rm_so, matches[1].rm_eo - matches[1].rm_so);
		size_t pos = value.find("$HOME");
		
		if (pos != std::string::npos)
			value.replace(pos, 5, home);
		return value;
	}
	
	return std::string();
}

static OSStatus findDirectory(const char* path, Boolean create, FSRef* location)
{
	struct stat info;
	if (stat(path, &info))
	{
		if (errno != ENOENT || !create)
			return catalogWriteError(errno);
		if (mkdir(path, 0755) && errno != EEXIST)
			return catalogWriteError(errno);
		if (stat(path, &info))
			return catalogWriteError(errno);
	}
	if (!S_ISDIR(info.st_mode))
		return errFSNotAFolder;
	return FSPathMakeRef(reinterpret_cast<const UInt8*>(path), location, nullptr);
}

OSStatus FSFindFolder(long vRefNum, OSType folderType, Boolean createFolder, FSRef* location)
{
	if (!location)
		return paramErr;

	if (vRefNum == kLocalDomain)
	{
		switch (folderType)
		{
		case kDomainLibraryFolderType:
			return findDirectory("/Library", createFolder, location);
		case kUtilitiesFolderType:
			return findDirectory("/Applications/Utilities", createFolder, location);
		case kApplicationsFolderType:
			return findDirectory("/Applications", createFolder, location);
		case kApplicationSupportFolderType:
			return findDirectory("/Library/Application Support", createFolder, location);
		case kPreferencesFolderType:
			return findDirectory("/Library/Preferences", createFolder, location);
		case kFontsFolderType:
			return findDirectory("/Library/Fonts", createFolder, location);
		case kSharedUserDataFolderType:
			return findDirectory("/Users/Shared", createFolder, location);
		case kScriptingAdditionsFolderType:
			return findDirectory("/Library/ScriptingAdditions", createFolder, location);
		case kInternetPlugInFolderType:
			return findDirectory("/Library/Internet Plug-Ins", createFolder, location);
		case kColorSyncProfilesFolderType:
		{
			OSStatus status = findDirectory("/Library/ColorSync", createFolder, location);
			return status ? status : findDirectory("/Library/ColorSync/Profiles", createFolder, location);
		}
		}
	}
	if (vRefNum == kOnSystemDisk && folderType == kApplicationSupportFolderType)
		return findDirectory("/Library/Application Support", createFolder, location);

	if (vRefNum == kUserDomain && (folderType == kDomainLibraryFolderType ||
		folderType == kPreferencesFolderType || folderType == kApplicationSupportFolderType ||
		folderType == kInternetPlugInFolderType ||
		folderType == kDocumentsFolderType))
	{
		FSRef home;
		OSStatus status = FSFindFolder(vRefNum, kVolumeRootFolderType, false, &home);
		if (status)
			return status;
		std::string path;
		if (!FSRefMakePath(&home, path))
			return fnfErr;
		if (path.back() != '/')
			path += '/';
		if (folderType == kDocumentsFolderType)
			return findDirectory((path + "Documents").c_str(), createFolder, location);
		path += "Library";
		status = findDirectory(path.c_str(), createFolder, location);
		if (status || folderType == kDomainLibraryFolderType)
			return status;
		if (folderType == kPreferencesFolderType)
			path += "/Preferences";
		else if (folderType == kInternetPlugInFolderType)
			path += "/Internet Plug-Ins";
		else
			path += "/Application Support";
		return findDirectory(path.c_str(), createFolder, location);
	}

	if ((folderType == kVolumeRootFolderType || folderType == kCurrentUserFolderType) &&
		vRefNum == kUserDomain)
	{
		CFURLRef home = CFCopyHomeDirectoryURLForUser(nullptr);
		if (!home)
			return fnfErr;
		UInt8 path[PATH_MAX];
		Boolean hasPath = CFURLGetFileSystemRepresentation(home, true, path, sizeof(path));
		CFRelease(home);
		OSStatus status = hasPath ? FSPathMakeRef(path, location, nullptr) : fnfErr;
		if (status != fnfErr)
			return status;
		const char* environmentHome = getenv("HOME");
		return environmentHome && environmentHome[0] == '/'
			? FSPathMakeRef(reinterpret_cast<const UInt8*>(environmentHome), location, nullptr)
			: fnfErr;
	}

	if (folderType == kTemporaryFolderType)
	{
		const char* tmpdir = getenv("TMPDIR");
		
		if (!tmpdir)
			tmpdir = "/tmp";
		
		FSPathMakeRef((const uint8_t*) tmpdir, location, nullptr);
		
		if (createFolder && access(tmpdir, F_OK) != 0)
			mkdir(tmpdir, 0777);
		
		return noErr;
	}
	else if (folderType == kDesktopFolderType || folderType == kSystemDesktopFolderType)
	{
		std::string xdgConfig = getUserDirsConfigPath();
		std::ifstream cfg(xdgConfig.c_str());
		std::string line, desktop;
		const char* home = getenv("HOME");
		
		desktop = home;
		desktop += "/Desktop";
	
		if (cfg.is_open())
		{
			while (std::getline(cfg, line))
			{
				if (line.compare(0, 17, "XDG_DESKTOP_DIR=\"") == 0)
				{
					std::string d = extractXDGValue(home, line);
					if (!d.empty())
						desktop = d;
					
					break;
				}
			}
		}
		
		FSPathMakeRef((const uint8_t*) desktop.c_str(), location, nullptr);
		
		if (createFolder && access(desktop.c_str(), F_OK) != 0)
			mkdir(desktop.c_str(), 0777);
		
		return noErr;
	}
	else
		return unimpErr;
}

struct OpaqueFSIterator
{
	DIR* stream;
	FSRef container;
	struct timespec modificationTime;
};

OSErr FSOpenIterator(const FSRef* container, FSIteratorFlags flags, FSIterator* iterator)
{
	if (!container || !iterator)
		return paramErr;
	*iterator = nullptr;
	if (flags != kFSIterateFlat)
		return errFSBadIteratorFlags;
	std::string path;
	if (!FSRefMakePath(container, path))
		return fnfErr;
	auto state = std::unique_ptr<OpaqueFSIterator>(new (std::nothrow) OpaqueFSIterator);
	if (!state)
		return memFullErr;
	state->stream = opendir(path.c_str());
	if (!state->stream)
		return catalogWriteError(errno);
	struct stat info;
	if (fstat(dirfd(state->stream), &info))
	{
		const OSErr error = catalogWriteError(errno);
		closedir(state->stream);
		return error;
	}
	state->container = *container;
	state->modificationTime = info.st_mtimespec;
	*iterator = state.release();
	return noErr;
}

OSErr FSCloseIterator(FSIterator iterator)
{
	if (!iterator)
		return paramErr;
	const OSErr status = closedir(iterator->stream) ? catalogWriteError(errno) : noErr;
	delete iterator;
	return status;
}

OSErr FSGetCatalogInfoBulk(FSIterator iterator, ItemCount maximumObjects, ItemCount* actualObjects,
	Boolean* containerChanged, FSCatalogInfoBitmap whichInfo, FSCatalogInfo* catalogInfos,
	FSRef* refs, FSSpecPtr specs, HFSUniStr255* names)
{
	if (!iterator || !actualObjects)
		return paramErr;
	*actualObjects = 0;
	if (!maximumObjects)
		return errFSBadItemCount;
	if (specs)
		return unimpErr;
	std::string parent;
	if (!FSRefMakePath(&iterator->container, parent))
		return fnfErr;
	if (parent.back() != '/')
		parent += '/';
	if (containerChanged)
	{
		struct stat info;
		if (fstat(dirfd(iterator->stream), &info))
			return catalogWriteError(errno);
		const auto previous = iterator->modificationTime;
		*containerChanged = previous.tv_sec != info.st_mtimespec.tv_sec ||
			previous.tv_nsec != info.st_mtimespec.tv_nsec;
		iterator->modificationTime = info.st_mtimespec;
	}
	while (*actualObjects < maximumObjects)
	{
		errno = 0;
		const dirent* entry = readdir(iterator->stream);
		if (!entry)
			return errno ? catalogWriteError(errno) : errFSNoMoreItems;
		if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, ".."))
			continue;
		const std::string path = parent + entry->d_name;
		FSRef ref;
		OSStatus status = FSPathMakeRef(reinterpret_cast<const UInt8*>(path.c_str()), &ref, nullptr);
		if (status == fnfErr)
			continue;
		const ItemCount index = *actualObjects;
		if (!status && (catalogInfos || names))
			status = FSGetCatalogInfo(&ref, whichInfo, catalogInfos ? &catalogInfos[index] : nullptr,
				names ? &names[index] : nullptr, nullptr, nullptr);
		if (status)
			return status;
		if (refs)
			refs[index] = ref;
		++*actualObjects;
	}
	return noErr;
}

static OSErr createUnicodeObject(const FSRef* parentRef, UniCharCount nameLength, const UniChar* name,
	FSCatalogInfoBitmap whichInfo, const FSCatalogInfo* catalogInfo, FSRef* newRef,
	FSSpecPtr newSpec, bool directory, UInt32* newDirID)
{
	if (!parentRef || !name || !nameLength || (whichInfo && !catalogInfo))
		return paramErr;
	if (newSpec)
		return unimpErr;
	for (UniCharCount i = 0; i < nameLength; ++i)
	{
		if (name[i] == '/' || name[i] == 0)
			return bdNamErr;
	}

	std::string path;
	if (!childPath(parentRef, nameLength, name, path))
		return fnfErr;
	if (directory)
	{
		if (mkdir(path.c_str(), 0777))
			return errno == EEXIST ? dupFNErr : catalogWriteError(errno);
	}
	else
	{
		const int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0666);
		if (fd < 0)
			return errno == EEXIST ? dupFNErr : catalogWriteError(errno);
		close(fd);
	}

	FSRef created;
	OSStatus status = noErr;
	if (newRef || newDirID || whichInfo)
		status = FSPathMakeRef(reinterpret_cast<const UInt8*>(path.c_str()), &created, nullptr);
	if (!status && whichInfo)
		status = FSSetCatalogInfo(&created, whichInfo, catalogInfo);
	FSCatalogInfo info;
	if (!status && newDirID)
		status = FSGetCatalogInfo(&created, kFSCatInfoNodeID, &info, nullptr, nullptr, nullptr);
	if (status)
	{
		remove(path.c_str());
		return status;
	}
	if (newRef)
		*newRef = created;
	if (newDirID)
		*newDirID = info.nodeID;
	return noErr;
}

OSErr FSCreateDirectoryUnicode(const FSRef* parentRef, UniCharCount nameLength, const UniChar* name,
	FSCatalogInfoBitmap whichInfo, const FSCatalogInfo* catalogInfo, FSRef* newRef,
	FSSpecPtr newSpec, UInt32* newDirID)
{
	return createUnicodeObject(parentRef, nameLength, name, whichInfo, catalogInfo, newRef,
		newSpec, true, newDirID);
}

OSErr FSCreateFileUnicode(const FSRef* parentRef, UniCharCount nameLength, const UniChar* name,
	FSCatalogInfoBitmap whichInfo, const FSCatalogInfo* catalogInfo, FSRef* newRef,
	FSSpecPtr newSpec)
{
	return createUnicodeObject(parentRef, nameLength, name, whichInfo, catalogInfo, newRef,
		newSpec, false, nullptr);
}

OSErr PBCreateDirectoryUnicodeSync(FSRefParam* paramBlock)
{
	std::string path;
	
	if (!FSRefParamMakePath(paramBlock, path))
		return fnfErr;
	if (mkdir(path.c_str(), 0777) == -1)
		return makeOSStatus(errno);
	
	if (paramBlock->newRef)
		FSPathMakeRef((uint8_t*) path.c_str(), paramBlock->newRef, nullptr);
	
	return noErr;
}

OSErr PBCreateFileUnicodeSync(FSRefParam* paramBlock)
{
	std::string path;
	
	if (!FSRefParamMakePath(paramBlock, path))
		return fnfErr;
	if (open(path.c_str(), O_CREAT|O_EXCL, 0666) == -1)
		return makeOSStatus(errno);
	
	if (paramBlock->newRef)
		FSPathMakeRef((uint8_t*) path.c_str(), paramBlock->newRef, nullptr);
	
	return noErr;
}

OSErr PBGetCatalogInfoSync(FSRefParam *paramBlock)
{
	STUB();
	return unimpErr;
}

OSErr PBMakeFSRefUnicodeSync(FSRefParam *paramBlock)
{
	std::string path;
	
	if (!paramBlock->newRef)
		return paramErr;
	if (!FSRefParamMakePath(paramBlock, path))
		return fnfErr;
	FSPathMakeRef((uint8_t*) path.c_str(), paramBlock->newRef, nullptr);
	
	return noErr;
}

OSErr FSIterateForks(const FSRef* ref, CatPositionRec* iterator, HFSUniStr255* name,
	SInt64* size, UInt64* physicalSize)
{
	if (!ref || !iterator)
		return paramErr;
	std::string path;
	if (!FSRefMakePath(ref, path))
		return fnfErr;
	if (iterator->initialize)
	{
		const ssize_t resourceSize = getxattr(path.c_str(), "com.apple.ResourceFork", nullptr, 0, 0, 0);
		return resourceSize > 0 ? unimpErr : errFSNoMoreItems;
	}
	struct stat info;
	if (lstat(path.c_str(), &info))
		return catalogWriteError(errno);
	if (!S_ISREG(info.st_mode))
		return paramErr;
	if (name)
		name->length = 0;
	if (size)
		*size = info.st_size;
	if (physicalSize)
		*physicalSize = static_cast<UInt64>(info.st_blocks) * 512;
	iterator->initialize = 1;
	return noErr;
}

OSErr FSOpenFork(const FSRef* ref, UniCharCount nameLength, const UniChar* name, SInt8 permissions, SInt16* fork)
{
	if (!ref || !fork || (nameLength && !name))
		return paramErr;
	if (nameLength)
		return unimpErr;
	constexpr int denyMask = 0x30;
	const int deny = permissions & denyMask;
	if (deny && deny != denyMask)
		return unimpErr;
	const int accessMode = permissions & ~denyMask;
	int mode;
	switch (accessMode)
	{
	case 0: mode = O_RDWR; break; // fsCurPerm
	case 1: mode = O_RDONLY; break;
	case 2: mode = O_WRONLY; break;
	case 3:
	case 4: mode = O_RDWR; break;
	default: return paramErr;
	}
	std::string path;
	if (!FSRefMakePath(ref, path))
		return fnfErr;
	int fd = open(path.c_str(), mode | O_NOFOLLOW);
	if (fd < 0 && accessMode == 0 && (errno == EACCES || errno == EROFS))
		fd = open(path.c_str(), O_RDONLY | O_NOFOLLOW);
	if (fd < 0)
		return catalogWriteError(errno);
	if (fd > SHRT_MAX)
	{
		close(fd);
		return tmfoErr;
	}
	if (deny && flock(fd, LOCK_EX | LOCK_NB))
	{
		const OSErr error = catalogWriteError(errno);
		close(fd);
		return error;
	}
	*fork = fd;
	return noErr;
}

OSErr FSCreateFork(const FSRef* ref, UniCharCount nameLength, const UniChar* name)
{
	if (!ref || (nameLength && !name))
		return paramErr;
	if (nameLength)
		return unimpErr;
	std::string path;
	if (!FSRefMakePath(ref, path))
		return fnfErr;
	struct stat info;
	if (lstat(path.c_str(), &info))
		return catalogWriteError(errno);
	if (!S_ISREG(info.st_mode))
		return paramErr;
	return info.st_size ? errFSForkExists : noErr;
}

OSErr FSGetForkSize(SInt16 fork, SInt64* size)
{
	if (!size)
		return paramErr;
	struct stat info;
	if (fstat(fork, &info))
		return catalogWriteError(errno);
	*size = info.st_size;
	return noErr;
}

static OSErr seekFork(SInt16 fork, UInt16 mode, SInt64 offset)
{
	static constexpr int origins[] = {SEEK_CUR, SEEK_SET, SEEK_END, SEEK_CUR};
	if (mode >= sizeof(origins) / sizeof(origins[0]))
		return paramErr;
	if (mode && lseek(fork, offset, origins[mode]) < 0)
		return catalogWriteError(errno);
	return noErr;
}

OSErr FSSetForkSize(SInt16 fork, UInt16 mode, SInt64 offset)
{
	SInt64 base = 0;
	if (mode == 0 || mode == 3)
	{
		base = lseek(fork, 0, SEEK_CUR);
		if (base < 0)
			return catalogWriteError(errno);
	}
	else if (mode == 2)
	{
		const OSErr status = FSGetForkSize(fork, &base);
		if (status)
			return status;
	}
	else if (mode != 1)
		return paramErr;
	SInt64 size;
	if (__builtin_add_overflow(base, mode ? offset : 0, &size) || size < 0)
		return paramErr;
	return ftruncate(fork, size) ? catalogWriteError(errno) : noErr;
}

static OSErr transferFork(SInt16 fork, UInt16 mode, SInt64 offset, ByteCount requested,
	void* readBuffer, const void* writeBuffer, ByteCount* actual, bool writing)
{
	if (actual)
		*actual = 0;
	if (requested && !(writing ? writeBuffer : readBuffer))
		return paramErr;
	constexpr UInt16 noCacheMask = 0x20;
	if (mode & noCacheMask)
	{
		// Disabling the file cache is advisory on this filesystem.
		fcntl(fork, F_NOCACHE, 1);
		mode &= ~noCacheMask;
	}
	const OSErr status = seekFork(fork, mode, offset);
	if (status)
		return status;

	ByteCount transferred = 0;
	OSErr result = noErr;
	while (transferred < requested)
	{
		const size_t remaining = std::min<ByteCount>(requested - transferred, SSIZE_MAX);
		const ssize_t count = writing
			? write(fork, static_cast<const char*>(writeBuffer) + transferred, remaining)
			: read(fork, static_cast<char*>(readBuffer) + transferred, remaining);
		if (count < 0 && errno == EINTR)
			continue;
		if (count <= 0)
		{
			result = count < 0 ? catalogWriteError(errno) : (writing ? ioErr : eofErr);
			break;
		}
		transferred += count;
	}
	if (actual)
		*actual = transferred;
	return result;
}

OSErr FSReadFork(SInt16 fork, UInt16 mode, SInt64 offset, ByteCount requested, void* buffer, ByteCount* actual)
{
	return transferFork(fork, mode, offset, requested, buffer, nullptr, actual, false);
}

OSErr FSWriteFork(SInt16 fork, UInt16 mode, SInt64 offset, ByteCount requested, const void* buffer, ByteCount* actual)
{
	return transferFork(fork, mode, offset, requested, nullptr, buffer, actual, true);
}

OSErr FSCloseFork(SInt16 fork)
{
	return close(fork) ? catalogWriteError(errno) : noErr;
}

OSErr PBOpenForkSync(FSForkIOParam* params)
{
	return params->ioResult = FSOpenFork(params->ref, params->forkNameLength, params->forkName,
		params->permissions, &params->forkRefNum);
}

OSErr PBReadForkSync(FSForkIOParam* params)
{
	ByteCount actual;
	const OSErr result = FSReadFork(params->forkRefNum, params->positionMode, params->positionOffset,
		params->requestCount, params->buffer, &actual);
	params->actualCount = actual;
	return params->ioResult = result;
}

OSErr PBWriteForkSync(FSForkIOParam* params)
{
	ByteCount actual;
	const OSErr result = FSWriteFork(params->forkRefNum, params->positionMode, params->positionOffset,
		params->requestCount, params->buffer, &actual);
	params->actualCount = actual;
	return params->ioResult = result;
}

OSErr PBIterateForksSync(FSForkIOParam* params)
{
	return params->ioResult = FSIterateForks(params->ref, &params->forkIterator, params->outForkName,
		nullptr, nullptr);
}

OSErr PBCloseForkSync(FSForkIOParam* params)
{
	return params->ioResult = FSCloseFork(params->forkRefNum);
}


namespace
{
void storeAliasField(UInt8* field, UInt32 value, size_t bytes)
{
	while (bytes)
	{
		field[--bytes] = value & 0xff;
		value >>= 8;
	}
}

void appendAliasField(std::vector<UInt8>& record, UInt16 tag, const void* data, size_t length)
{
	const size_t offset = record.size();
	record.resize(offset + 4 + length + (length & 1));
	storeAliasField(record.data() + offset, tag, 2);
	storeAliasField(record.data() + offset + 2, length, 2);
	if (length)
		memcpy(record.data() + offset + 4, data, length);
}

void appendAliasName(std::vector<UInt8>& record, UInt16 tag, CFStringRef name,
	UInt8* legacyName, size_t maxLegacyLength)
{
	CFRange range = CFRangeMake(0, CFStringGetLength(name));
	CFIndex written = 0;
	CFStringGetBytes(name, range, kCFStringEncodingMacRoman, '?', false,
		legacyName + 1, maxLegacyLength, &written);
	legacyName[0] = written;

	std::vector<UInt8> unicode(2 + range.length * 2);
	storeAliasField(unicode.data(), range.length, 2);
	CFStringGetBytes(name, range, kCFStringEncodingUTF16BE, 0, false,
		unicode.data() + 2, range.length * 2, nullptr);
	appendAliasField(record, tag, unicode.data(), unicode.size());
}

std::string aliasParentPath(const std::string& path)
{
	const size_t separator = path.rfind('/');
	return separator == 0 ? "/" : path.substr(0, separator);
}
}

OSErr FSNewAlias(const FSRef* fromFile, const FSRef* target, AliasHandle* alias)
{
	if (!alias)
		return paramErr;
	*alias = nullptr;
	std::string targetPath;
	if (!target || !FSRefMakePath(target, targetPath))
		return fnfErr;

	struct stat targetInfo;
	if (stat(targetPath.c_str(), &targetInfo))
		return makeOSStatus(errno);

	std::string parent = aliasParentPath(targetPath);
	struct stat parentInfo;
	if (stat(parent.c_str(), &parentInfo))
		return makeOSStatus(errno);

	// Find the containing volume through the guest namespace.
	std::string mountpoint = targetPath;
	struct stat volumeInfo = targetInfo;
	while (mountpoint != "/")
	{
		std::string ancestor = aliasParentPath(mountpoint);
		struct stat ancestorInfo;
		if (stat(ancestor.c_str(), &ancestorInfo) || ancestorInfo.st_dev != targetInfo.st_dev)
			break;
		mountpoint = std::move(ancestor);
		volumeInfo = ancestorInfo;
	}

	UInt16 levelsFromSource = UINT16_MAX;
	UInt16 levelsToTarget = UINT16_MAX;
	if (fromFile)
	{
		std::string sourcePath;
		if (!FSRefMakePath(fromFile, sourcePath))
			return fnfErr;
		struct stat sourceInfo;
		if (stat(sourcePath.c_str(), &sourceInfo))
			return makeOSStatus(errno);
		if (sourceInfo.st_dev == targetInfo.st_dev)
		{

			std::string sourceParent = aliasParentPath(sourcePath);
			levelsFromSource = 0;
			while (sourceParent != "/" && sourceParent != parent
				&& parent.compare(0, sourceParent.size() + 1, sourceParent + "/") != 0)
			{
				sourceParent = aliasParentPath(sourceParent);
				++levelsFromSource;
			}
			const size_t commonPrefix = sourceParent == "/" ? 0 : sourceParent.size();
			levelsToTarget = std::count(parent.begin() + commonPrefix, parent.end(), '/');
			if (parent == "/")
				levelsToTarget = 0;
		}
	}

	const std::string volumeName = mountpoint == "/" ? "/" : mountpoint.substr(mountpoint.rfind('/') + 1);
	const std::string filename = targetPath == "/" ? volumeName : targetPath.substr(targetPath.rfind('/') + 1);
	CFStringRef name = CFStringCreateWithCString(nullptr, filename.c_str(), kCFStringEncodingUTF8);
	CFStringRef volume = CFStringCreateWithCString(nullptr, volumeName.c_str(), kCFStringEncodingUTF8);
	if (!name || !volume)
	{
		if (name)
			CFRelease(name);
		if (volume)
			CFRelease(volume);
		return bdNamErr;
	}

	// Version 2 alias records have a fixed header and tagged path and Unicode fields.
	std::vector<UInt8> record(150);
	constexpr UInt32 macEpochOffset = 2082844800U;
	storeAliasField(record.data() + 6, 2, 2);
	storeAliasField(record.data() + 8, S_ISDIR(targetInfo.st_mode) ? 1 : 0, 2);
	storeAliasField(record.data() + 38, volumeInfo.st_birthtime + macEpochOffset, 4);
	storeAliasField(record.data() + 46, parentInfo.st_ino, 4);
	storeAliasField(record.data() + 114, targetInfo.st_ino, 4);
	storeAliasField(record.data() + 118, targetInfo.st_birthtime + macEpochOffset, 4);
	storeAliasField(record.data() + 130, levelsFromSource, 2);
	storeAliasField(record.data() + 132, levelsToTarget, 2);

	FSCatalogInfo catalog{};
	if (!S_ISDIR(targetInfo.st_mode)
		&& FSGetCatalogInfo(target, kFSCatInfoFinderInfo, &catalog, nullptr, nullptr, nullptr) == noErr)
	{
		memcpy(record.data() + 122, catalog.finderInfo + 4, 4);
		memcpy(record.data() + 126, catalog.finderInfo, 4);
	}
	// The tag append can reallocate the record, so write each Pascal name first.
	appendAliasName(record, 14, name, record.data() + 50, 63);
	appendAliasName(record, 15, volume, record.data() + 10, 27);
	CFRelease(name);
	CFRelease(volume);
	const size_t relativeStart = mountpoint == "/" ? 1 : mountpoint.size();
	appendAliasField(record, 18, targetPath.data() + relativeStart, targetPath.size() - relativeStart);
	appendAliasField(record, 19, mountpoint.data(), mountpoint.size());
	appendAliasField(record, UINT16_MAX, nullptr, 0);
	if (record.size() > UINT16_MAX)
		return bdNamErr;
	storeAliasField(record.data() + 4, record.size(), 2);

	Handle data = nullptr;
	OSErr error = PtrToHand(record.data(), &data, record.size());
	if (error == noErr)
		*alias = reinterpret_cast<AliasHandle>(data);
	return error;
}
