#include <ServiceManagement/ServiceManagement.h>
#include <errno.h>
#include <launch.h>
#include <grp.h>
#include <pwd.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define STUB() (printf("STUB CALLED: %s:%i\n\t\t%s\n", __FILE__, __LINE__, __PRETTY_FUNCTION__))

const CFStringRef kSMDomainSystemLaunchd = CFSTR("kSMDomainSystemLaunchd");

const CFStringRef kSMDomainUserLaunchd = CFSTR("kSMDomainUserLaunchd");

const CFStringRef kSMErrorDomainIPC = CFSTR("kSMErrorDomainIPC");

const CFStringRef kSMErrorDomainFramework = CFSTR("kSMErrorDomainFramework");

const CFStringRef kSMErrorDomainLaunchd = CFSTR("kSMErrorDomainLaunchd");

CFDictionaryRef SMJobCopyDictionary(CFStringRef domain, CFStringRef jobLabel) {
  STUB();
  return NULL;
}

CFArrayRef SMCopyAllJobDictionaries(CFStringRef domain) {
  STUB();
  return NULL;
}

static launch_data_t createLaunchString(CFStringRef value)
{
  if (CFGetTypeID(value) != CFStringGetTypeID())
    return NULL;
  char string[4096];
  CFIndex length = CFStringGetLength(value);
  CFIndex written = 0;
  if (CFStringGetBytes(value, CFRangeMake(0, length), kCFStringEncodingUTF8, 0, false,
                       (UInt8 *)string, sizeof(string) - 1, &written) != length ||
      memchr(string, 0, (size_t)written))
    return NULL;
  string[written] = 0;
  return launch_data_new_string(string);
}

static launch_data_t createLaunchValue(CFTypeRef value, unsigned depth)
{
  if (depth == 64)
    return NULL;
  CFTypeID type = CFGetTypeID(value);
  if (type == CFStringGetTypeID())
    return createLaunchString(value);
  if (type == CFBooleanGetTypeID())
    return launch_data_new_bool(CFBooleanGetValue(value));
  if (type == CFDataGetTypeID())
    return launch_data_new_opaque(CFDataGetBytePtr(value), CFDataGetLength(value));
  if (type == CFNumberGetTypeID()) {
    if (CFNumberIsFloatType(value)) {
      double real;
      return CFNumberGetValue(value, kCFNumberDoubleType, &real) ? launch_data_new_real(real) : NULL;
    }
    long long integer;
    return CFNumberGetValue(value, kCFNumberLongLongType, &integer) ? launch_data_new_integer(integer) : NULL;
  }
  if (type == CFArrayGetTypeID()) {
    launch_data_t array = launch_data_alloc(LAUNCH_DATA_ARRAY);
    if (!array)
      return NULL;
    for (CFIndex i = 0; i < CFArrayGetCount(value); ++i) {
      launch_data_t item = createLaunchValue(CFArrayGetValueAtIndex(value, i), depth + 1);
      if (!item) {
        launch_data_free(array);
        return NULL;
      }
      launch_data_array_set_index(array, item, i);
    }
    return array;
  }
  if (type == CFDictionaryGetTypeID()) {
    CFIndex count = CFDictionaryGetCount(value);
    const void **keys = calloc(count ? (size_t)count : 1, sizeof(*keys));
    if (!keys)
      return NULL;
    launch_data_t dictionary = launch_data_alloc(LAUNCH_DATA_DICTIONARY);
    if (!dictionary) {
      free(keys);
      return NULL;
    }
    CFDictionaryGetKeysAndValues(value, keys, NULL);
    for (CFIndex i = 0; i < count; ++i) {
      launch_data_t key = createLaunchString(keys[i]);
      launch_data_t item = key ? createLaunchValue(CFDictionaryGetValue(value, keys[i]), depth + 1) : NULL;
      if (!item) {
        if (key)
          launch_data_free(key);
        launch_data_free(dictionary);
        dictionary = NULL;
        break;
      }
      launch_data_dict_insert(dictionary, item, launch_data_get_string(key));
      launch_data_free(key);
    }
    free(keys);
    return dictionary;
  }
  return NULL;
}

static Boolean setJobError(CFErrorRef *error, CFStringRef domain, CFIndex code)
{
  if (error)
    *error = CFErrorCreate(NULL, domain, code, NULL);
  return false;
}

static Boolean sendUserJobCommand(CFStringRef domain, const char *command, launch_data_t value, CFErrorRef *error)
{
  if (!value)
    return setJobError(error, kSMErrorDomainFramework, kSMErrorInvalidPlist);
  // launch_msg connects to the caller's launchd. It cannot select the system
  // domain with an AuthorizationRef, so only service the user domain here.
  if (!CFEqual(domain, kSMDomainUserLaunchd)) {
    launch_data_free(value);
    return setJobError(error, kSMErrorDomainFramework, kSMErrorAuthorizationFailure);
  }
  launch_data_t message = launch_data_alloc(LAUNCH_DATA_DICTIONARY);
  if (!message) {
    launch_data_free(value);
    return setJobError(error, kCFErrorDomainPOSIX, ENOMEM);
  }
  launch_data_dict_insert(message, value, command);
  launch_data_t reply = launch_msg(message);
  int connectionError = errno;
  launch_data_free(message);
  if (!reply)
    return setJobError(error, kSMErrorDomainIPC, connectionError);
  int status = launch_data_get_type(reply) == LAUNCH_DATA_ERRNO ? launch_data_get_errno(reply) : EPROTO;
  launch_data_free(reply);
  if (!status)
    return true;
  if (status == ESRCH || (status == ENOENT && !strcmp(command, LAUNCH_KEY_REMOVEJOB)))
    return setJobError(error, kSMErrorDomainFramework, kSMErrorJobNotFound);
  return setJobError(error, kSMErrorDomainLaunchd, status);
}

Boolean SMJobSubmit(CFStringRef domain, CFDictionaryRef job, AuthorizationRef auth, CFErrorRef *outError) {
  if (CFGetTypeID(job) != CFDictionaryGetTypeID())
    return setJobError(outError, kSMErrorDomainFramework, kSMErrorInvalidPlist);
  if (!CFEqual(domain, kSMDomainUserLaunchd))
    return setJobError(outError, kSMErrorDomainFramework, kSMErrorAuthorizationFailure);
  launch_data_t value = createLaunchValue(job, 0);
  if (!value)
    return setJobError(outError, kSMErrorDomainFramework, kSMErrorInvalidPlist);

  // A Darling prefix can use the same launchd for user jobs and daemons.
  // Set the caller's credentials so a user job never inherits launchd's UID.
  struct passwd user, *userResult;
  struct group group, *groupResult;
  char userBuffer[4096], groupBuffer[4096];
  if (getpwuid_r(geteuid(), &user, userBuffer, sizeof(userBuffer), &userResult) || !userResult ||
      getgrgid_r(getegid(), &group, groupBuffer, sizeof(groupBuffer), &groupResult) || !groupResult) {
    launch_data_free(value);
    return setJobError(outError, kSMErrorDomainFramework, kSMErrorAuthorizationFailure);
  }
  launch_data_t userName = launch_data_new_string(user.pw_name);
  launch_data_t groupName = launch_data_new_string(group.gr_name);
  if (!userName || !groupName) {
    launch_data_free(value);
    if (userName)
      launch_data_free(userName);
    if (groupName)
      launch_data_free(groupName);
    return setJobError(outError, kCFErrorDomainPOSIX, ENOMEM);
  }
  launch_data_dict_insert(value, userName, LAUNCH_JOBKEY_USERNAME);
  launch_data_dict_insert(value, groupName, LAUNCH_JOBKEY_GROUPNAME);
  return sendUserJobCommand(domain, LAUNCH_KEY_SUBMITJOB, value, outError);
}

Boolean SMJobRemove(CFStringRef domain, CFStringRef jobLabel, AuthorizationRef auth, Boolean wait, CFErrorRef *outError) {
  // The legacy launchd protocol replies after unregistering the job.
  return sendUserJobCommand(domain, LAUNCH_KEY_REMOVEJOB, createLaunchString(jobLabel), outError);
}

#if !(TARGET_OS_IPHONE || TARGET_IPHONE_SIMULATOR)

Boolean SMJobBless(CFStringRef domain, CFStringRef executableLabel, AuthorizationRef auth, CFErrorRef *outError) {
  STUB();
  return 1;
}

Boolean SMLoginItemSetEnabled(CFStringRef identifier, Boolean enabled) {
  STUB();
  return 1;
}

#endif
