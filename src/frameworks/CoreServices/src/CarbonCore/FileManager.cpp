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
#include <sys/types.h>
#include <unistd.h>
#include <algorithm>
#include <memory>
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

bool FSRefParamMakePath(const FSRefParam* param, std::string& out)
{
	std::string dir;
	CFStringRef str;
	std::unique_ptr<char[]> buf;
	size_t bufsize;
	Boolean success;
	
	if (!FSRefMakePath(param->ref, dir))
		return false;
	
	out = dir;
	if (out.back() != '/')
		out += '/';
	
	str = CFStringCreateWithCharacters(NULL, param->name, param->nameLength);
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
	if (copyfile(from.c_str(), dest.c_str(), state, COPYFILE_ALL | COPYFILE_RECURSIVE | mode) != 0)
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

	// Match libsystem_kernel's saved-reference format for filesystems without native handles.
	constexpr int savedMountID = -100;
	constexpr int savedRefCount = 200;
	if (left.mount_id == savedMountID)
	{
		if (left.index < 0 || left.index >= savedRefCount ||
			right.index < 0 || right.index >= savedRefCount)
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
	catalogVolumes.push_back({device, volumeCaseSensitivity(path, device)});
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

OSErr FSSetCatalogInfo(const FSRef* ref, FSCatalogInfoBitmap infoBits, const FSCatalogInfo* info)
{
	if (!ref || (infoBits && !info))
		return paramErr;
	constexpr FSCatalogInfoBitmap supported = kFSCatInfoNodeFlags | kFSCatInfoPermissions | kFSCatInfoSetOwnership;
	if (infoBits & ~supported)
		return errFSBadInfoBitmap;

	std::string path;
	if (!FSRefMakePath(ref, path))
		return fnfErr;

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
		CFStringRef cfstr = CFStringCreateWithCString(NULL, path.c_str(), kCFStringEncodingUTF8);
		nameOut->length = std::min<size_t>(path.length(), 255);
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
	
		if (infoBits & (kFSCatInfoParentDirID|kFSCatInfoNodeID))
		{
			/*
			if (infoBits & kFSCatInfoNodeID)
				infoOut->nodeID = ref->inodes[0];
			for (int i = FSRef_MAX_DEPTH-1; i > 0; i--)
			{
				if (ref->inodes[i] == 0)
					continue;
				
				if (infoBits & kFSCatInfoParentDirID)
					infoOut->parentDirID = ref->inodes[i-1];
				if (infoBits & kFSCatInfoNodeID)
					infoOut->nodeID = ref->inodes[i];
			}
			*/
			// TODO
		}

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
			infoOut->createDate = Darling::time_tToUTC(st.st_ctime);
		if (infoBits & kFSCatInfoContentMod)
			infoOut->attributeModDate = infoOut->contentModDate = Darling::time_tToUTC(st.st_mtime);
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

// TODO: Test this function!
OSStatus FSFindFolder(long vRefNum, OSType folderType, Boolean createFolder, FSRef* location)
{
	if (!location)
		return paramErr;

	if (vRefNum == kLocalDomain &&
		(folderType == kUtilitiesFolderType || folderType == kApplicationSupportFolderType))
	{
		const char* path = folderType == kUtilitiesFolderType ?
			"/Applications/Utilities" : "/Library/Application Support";
		struct stat info;
		if (stat(path, &info))
		{
			if (errno != ENOENT || !createFolder)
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

	if (folderType == kVolumeRootFolderType && vRefNum == kUserDomain)
	{
		CFURLRef home = CFCopyHomeDirectoryURLForUser(nullptr);
		if (!home)
			return fnfErr;
		UInt8 path[PATH_MAX];
		Boolean hasPath = CFURLGetFileSystemRepresentation(home, true, path, sizeof(path));
		CFRelease(home);
		return hasPath ? FSPathMakeRef(path, location, nullptr) : fnfErr;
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

OSErr PBOpenForkSync(FSForkIOParam *paramBlock)
{
	STUB();
	return unimpErr;
}

OSErr PBReadForkSync(FSForkIOParam *paramBlock)
{
	STUB();
	return unimpErr;
}

OSErr PBWriteForkSync(FSForkIOParam *paramBlock)
{
	STUB();
	return unimpErr;
}

OSErr PBIterateForksSync(FSForkIOParam *paramBlock)
{
	STUB();
	return unimpErr;
}

OSErr PBCloseForkSync(FSForkIOParam *paramBlock)
{
	STUB();
	return unimpErr;
}

