// CFLAGS: -framework CoreFoundation
#include <CoreFoundation/CFArray.h>
#include <CoreFoundation/CFData.h>
#include <CoreFoundation/CFNumber.h>
#include <CoreFoundation/CFError.h>
#include <CoreFoundation/CFURL.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static CFURLRef fileURL(const char *path)
{
    return CFURLCreateFromFileSystemRepresentation(NULL, (const UInt8 *)path, strlen(path), false);
}

int main(void)
{
    char directory[] = "/tmp/darling-bookmark.XXXXXX";
    assert(mkdtemp(directory));
    char original[sizeof(directory) + 24];
    char renamed[sizeof(directory) + 24];
    snprintf(original, sizeof(original), "%s/Original file", directory);
    snprintf(renamed, sizeof(renamed), "%s/Renamed file", directory);
    FILE *file = fopen(original, "wx");
    assert(file);
    assert(fclose(file) == 0);

    CFURLRef originalURL = fileURL(original);
    CFErrorRef error = NULL;
    const void *property = kCFURLIsRegularFileKey;
    CFArrayRef properties = CFArrayCreate(NULL, &property, 1, &kCFTypeArrayCallBacks);
    CFDataRef bookmark = CFURLCreateBookmarkData(NULL, originalURL, 0, properties, NULL, &error);
    CFTypeRef regularFile = CFURLCreateResourcePropertyForKeyFromBookmarkData(NULL, kCFURLIsRegularFileKey, bookmark);
    assert(regularFile == kCFBooleanTrue);
    CFRelease(regularFile);
    assert(bookmark && !error);
    assert(CFDataGetLength(bookmark) > 4 && !memcmp(CFDataGetBytePtr(bookmark), "book", 4));

    Boolean stale = true;
    CFURLRef resolved = CFURLCreateByResolvingBookmarkData(NULL, bookmark, 0, NULL, properties, &stale, &error);
    CFRelease(properties);
    assert(resolved && !stale && !error && CFEqual(resolved, originalURL));
    CFRelease(resolved);

    assert(rename(original, renamed) == 0);
    file = fopen(original, "wx");
    assert(file);
    assert(fclose(file) == 0);

    CFURLRef renamedURL = fileURL(renamed);
    resolved = CFURLCreateByResolvingBookmarkData(NULL, bookmark, 0, NULL, NULL, &stale, &error);
    assert(resolved && stale && !error && CFEqual(resolved, renamedURL));
    CFRelease(resolved);

    assert(unlink(renamed) == 0);
    assert(!CFURLCreateByResolvingBookmarkData(NULL, bookmark, 0, NULL, NULL, &stale, &error));
    assert(stale && error);
    CFRelease(error);
    error = NULL;

    CFDataRef truncated = CFDataCreate(NULL, CFDataGetBytePtr(bookmark), 52);
    assert(!CFURLCreateByResolvingBookmarkData(NULL, truncated, 0, NULL, NULL, &stale, &error));
    assert(error);
    CFRelease(error);
    CFRelease(truncated);

    CFRelease(renamedURL);
    CFRelease(originalURL);
    CFRelease(bookmark);
    assert(unlink(original) == 0);
    assert(rmdir(directory) == 0);
    return 0;
}
