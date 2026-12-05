#import "WebKitFileURL.h"
#import <Foundation/Foundation.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#if !defined(__arm64__)
extern int __darling_vchroot_expand(const char *path, char *out);
#endif

enum { WebKitPathCapacity = 4096 };

#if defined(__arm64__)
static BOOL ExpandGuestPathThroughProc(const char *path, char output[WebKitPathCapacity])
{
    if (path[0] != '/' || strlen(path) >= WebKitPathCapacity)
        return NO;

    char ancestor[WebKitPathCapacity];
    strcpy(ancestor, path);
    size_t prefixLength = strlen(ancestor);
    int fd;
    for (;;) {
        fd = open(ancestor, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd >= 0)
            break;
        if (errno != ENOENT || prefixLength <= 1)
            return NO;
        char *slash = strrchr(ancestor, '/');
        prefixLength = slash == ancestor ? 1 : (size_t)(slash - ancestor);
        ancestor[prefixLength] = '\0';
    }

    char link[64];
    snprintf(link, sizeof(link), "/Volumes/SystemRoot/proc/self/fd/%d", fd);
    ssize_t length = readlink(link, output, WebKitPathCapacity);
    close(fd);
    if (length <= 0 || length >= WebKitPathCapacity || output[0] != '/')
        return NO;
    output[length] = '\0';

    // Preserve unresolved components so WebKit can report a load failure.
    const char *tail = path + prefixLength;
    if (!*tail)
        return YES;
    if (*tail == '/')
        ++tail;
    const char *separator = output[length - 1] == '/' ? "" : "/";
    return strlcat(output, separator, WebKitPathCapacity) < WebKitPathCapacity
        && strlcat(output, tail, WebKitPathCapacity) < WebKitPathCapacity;
}
#endif

static BOOL ExpandGuestPath(const char *path, char output[WebKitPathCapacity])
{
#if defined(__arm64__)
    // Some ARM64 libSystem slices omit the vchroot bridge.
    int (*expand)(const char *, char *) = dlsym(RTLD_DEFAULT, "__darling_vchroot_expand");
    if (expand)
        return expand(path, output) == 0;

    return ExpandGuestPathThroughProc(path, output);
#else
    return __darling_vchroot_expand(path, output) == 0;
#endif
}

static NSURL *URLWithPath(NSURL *original, NSString *path)
{
    NSString *absolute = original.absoluteString;
    NSRange suffix = [absolute rangeOfCharacterFromSet:[NSCharacterSet characterSetWithCharactersInString:@"?#"]];
    NSString *bare = suffix.location == NSNotFound ? absolute : [absolute substringToIndex:suffix.location];
    NSURL *result = [NSURL fileURLWithPath:path isDirectory:[bare hasSuffix:@"/"]];
    if (suffix.location == NSNotFound)
        return result;
    return [NSURL URLWithString:[result.absoluteString
        stringByAppendingString:[absolute substringFromIndex:suffix.location]]];
}

NSURL *DarlingWebKitHostURL(NSURL *url)
{
    if (!url.isFileURL)
        return url;
    NSString *host = url.host;
    if (host.length && ![[host lowercaseString] isEqualToString:@"localhost"])
        return nil;

    char guestPath[WebKitPathCapacity];
    char hostPath[WebKitPathCapacity];
    if (![url getFileSystemRepresentation:guestPath maxLength:sizeof(guestPath)]
        || !ExpandGuestPath(guestPath, hostPath))
        return nil;

    NSString *path = [[NSFileManager defaultManager] stringWithFileSystemRepresentation:hostPath
        length:strlen(hostPath)];
    return path ? URLWithPath(url, path) : nil;
}

NSURL *DarlingWebKitGuestURL(NSURL *url)
{
    if (!url.isFileURL)
        return url;

    char root[WebKitPathCapacity];
    if (!ExpandGuestPath("/", root))
        return nil;
    NSString *prefix = [[NSFileManager defaultManager] stringWithFileSystemRepresentation:root length:strlen(root)];
    NSString *path = url.path;
    if (!path.length || !prefix.length)
        return nil;

    if ([prefix isEqualToString:@"/"])
        return url;
    if ([path isEqualToString:prefix])
        return URLWithPath(url, @"/");

    NSString *directory = [prefix hasSuffix:@"/"] ? prefix : [prefix stringByAppendingString:@"/"];
    if ([path hasPrefix:directory])
        return URLWithPath(url, [path substringFromIndex:directory.length - 1]);
    return URLWithPath(url, [@"/Volumes/SystemRoot" stringByAppendingString:path]);
}
