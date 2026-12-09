#include <CoreServices/UnicodeConverter.h>
#include <CarbonCore/TextCommon.h>
#include <CarbonCore/MacErrors.h>
#include <CoreFoundation/CFString.h>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <iconv.h>
#include <new>

struct OpaqueTextToUnicodeInfo {
    iconv_t converter;
};

struct OpaqueUnicodeToTextInfo {
    iconv_t converter;
};

#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
static constexpr const char *nativeUTF16 = "UTF-16LE";
#else
static constexpr const char *nativeUTF16 = "UTF-16BE";
#endif

template<typename Info>
static OSStatus createConverter(TextEncoding encoding, Info **result, bool toUnicode)
{
    if (!result)
        return paramErr;
    *result = nullptr;

    CFStringRef name = CFStringConvertEncodingToIANACharSetName(encoding);
    char encodingName[64];
    if (!name || !CFStringGetCString(name, encodingName, sizeof(encodingName), kCFStringEncodingASCII))
        return kTextUnsupportedEncodingErr;

    iconv_t converter = toUnicode ? iconv_open(nativeUTF16, encodingName)
                                  : iconv_open(encodingName, nativeUTF16);
    if (converter == reinterpret_cast<iconv_t>(-1))
        return errno == ENOMEM ? memFullErr : kTECNoConversionPathErr;

    Info *info = new (std::nothrow) Info{converter};
    if (!info) {
        iconv_close(converter);
        return memFullErr;
    }
    *result = info;
    return noErr;
}

OSStatus CreateTextToUnicodeInfo(ConstUnicodeMappingPtr mapping, TextToUnicodeInfo *result)
{
    if (!mapping || !result)
        return paramErr;
    if (mapping->unicodeEncoding != kTextEncodingUnicodeDefault)
        return kTextUnsupportedEncodingErr;
    return CreateTextToUnicodeInfoByEncoding(mapping->otherEncoding, result);
}

OSStatus CreateTextToUnicodeInfoByEncoding(TextEncoding encoding, TextToUnicodeInfo *result)
{
    return createConverter(encoding, result, true);
}

OSStatus CreateUnicodeToTextInfo(ConstUnicodeMappingPtr mapping, UnicodeToTextInfo *result)
{
    if (!mapping || !result)
        return paramErr;
    if (mapping->unicodeEncoding != kTextEncodingUnicodeDefault)
        return kTextUnsupportedEncodingErr;
    return CreateUnicodeToTextInfoByEncoding(mapping->otherEncoding, result);
}

OSStatus CreateUnicodeToTextInfoByEncoding(TextEncoding encoding, UnicodeToTextInfo *result)
{
    return createConverter(encoding, result, false);
}

OSStatus CreateUnicodeToTextRunInfo(ItemCount iNumberOfMappings,
                                    const UnicodeMapping iUnicodeMappings[],
                                    UnicodeToTextRunInfo * oUnicodeToTextInfo)
{
    printf("STUB %s\n", __PRETTY_FUNCTION__);
    return 0;
}

OSStatus CreateUnicodeToTextRunInfoByEncoding(ItemCount iNumberOfEncodings,
                                              const TextEncoding iEncodings[],
                                              UnicodeToTextRunInfo *oUnicodeToTextInfo)
{
    printf("STUB %s\n", __PRETTY_FUNCTION__);
    return 0;
}

OSStatus CreateUnicodeToTextRunInfoByScriptCode(ItemCount iNumberOfScriptCodes,
                                                const ScriptCode iScripts[],
                                                UnicodeToTextRunInfo *oUnicodeToTextInfo)
{
    printf("STUB %s\n", __PRETTY_FUNCTION__);
    return 0;
}

OSStatus ChangeTextToUnicodeInfo(TextToUnicodeInfo ioTextToUnicodeInfo, ConstUnicodeMappingPtr iUnicodeMapping)
{
    printf("STUB %s\n", __PRETTY_FUNCTION__);
    return 0;
}

OSStatus ChangeUnicodeToTextInfo(UnicodeToTextInfo ioUnicodeToTextInfo, ConstUnicodeMappingPtr iUnicodeMapping)
{
    printf("STUB %s\n", __PRETTY_FUNCTION__);
    return 0;
}

template<typename Info>
static OSStatus disposeConverter(Info **info)
{
    if (!info || !*info)
        return paramErr;
    iconv_close((*info)->converter);
    delete *info;
    *info = nullptr;
    return noErr;
}

OSStatus DisposeTextToUnicodeInfo(TextToUnicodeInfo *info)
{
    return disposeConverter(info);
}

OSStatus DisposeUnicodeToTextInfo(UnicodeToTextInfo *info)
{
    return disposeConverter(info);
}

OSStatus DisposeUnicodeToTextRunInfo(UnicodeToTextRunInfo * ioUnicodeToTextRunInfo)
{
    printf("STUB %s\n", __PRETTY_FUNCTION__);
    return 0;
}

static size_t unicodeScalarSize(const char *source, size_t remaining)
{
    UniChar characters[2] = {};
    if (remaining < sizeof(UniChar))
        return 0;
    memcpy(characters, source, sizeof(UniChar));
    if (characters[0] < 0xd800 || characters[0] > 0xdfff)
        return sizeof(UniChar);
    if (characters[0] > 0xdbff || remaining < sizeof(characters))
        return 0;
    memcpy(&characters[1], source + sizeof(UniChar), sizeof(UniChar));
    return characters[1] >= 0xdc00 && characters[1] <= 0xdfff ? sizeof(characters) : 0;
}

static OSStatus convert(iconv_t converter, bool fromUnicode, const void *input,
                        ByteCount inputSize, void *output, ByteCount outputSize,
                        OptionBits flags, ItemCount offsetCount, ItemCount *offsetsWritten,
                        ByteCount *inputRead, ByteCount *outputWritten)
{
    if (inputRead)
        *inputRead = 0;
    if (outputWritten)
        *outputWritten = 0;
    if (offsetsWritten)
        *offsetsWritten = 0;
    if ((!input && inputSize) || (!output && outputSize))
        return paramErr;
    if (offsetCount || (flags & ~(kUnicodeUseFallbacksMask | kUnicodeKeepInfoMask |
                                  kUnicodeStringUnterminatedMask)))
        return unimpErr;

    if (!(flags & kUnicodeKeepInfoMask))
        iconv(converter, nullptr, nullptr, nullptr, nullptr);

    char empty = 0;
    char *source = input ? const_cast<char *>(static_cast<const char *>(input)) : &empty;
    char *target = output ? static_cast<char *>(output) : &empty;
    size_t inputLeft = inputSize;
    size_t outputLeft = outputSize;
    OSStatus status = noErr;
    bool usedFallback = false;

    while (inputLeft) {
        if (iconv(converter, &source, &inputLeft, &target, &outputLeft) != size_t(-1))
            break;
        if (errno == E2BIG) {
            status = kTECOutputBufferFullStatus;
            break;
        }
        if (errno == EINVAL) {
            status = kTECPartialCharErr;
            break;
        }

        size_t scalarSize = fromUnicode ? unicodeScalarSize(source, inputLeft) : 0;
        if (!scalarSize || !(flags & kUnicodeUseFallbacksMask)) {
            status = scalarSize ? kTECUnmappableElementErr : kTextMalformedInputErr;
            break;
        }

        UniChar replacement = '?';
        char *replacementSource = reinterpret_cast<char *>(&replacement);
        size_t replacementLeft = sizeof(replacement);
        if (iconv(converter, &replacementSource, &replacementLeft, &target, &outputLeft) == size_t(-1)) {
            status = errno == E2BIG ? kTECOutputBufferFullStatus : kTECUnmappableElementErr;
            break;
        }
        source += scalarSize;
        inputLeft -= scalarSize;
        usedFallback = true;
    }

    if (status == noErr && !(flags & kUnicodeStringUnterminatedMask) &&
        iconv(converter, nullptr, nullptr, &target, &outputLeft) == size_t(-1))
        status = kTECOutputBufferFullStatus;
    if (inputRead)
        *inputRead = inputSize - inputLeft;
    if (outputWritten)
        *outputWritten = outputSize - outputLeft;
    return status == noErr && usedFallback ? kTECUsedFallbacksStatus : status;
}

OSStatus ConvertFromTextToUnicode(TextToUnicodeInfo info, ByteCount sourceLength,
                                  ConstLogicalAddress source, OptionBits flags,
                                  ItemCount offsetCount, const ByteOffset [],
                                  ItemCount *offsetsWritten, ByteOffset [],
                                  ByteCount outputSize, ByteCount *sourceRead,
                                  ByteCount *outputWritten, UniChar output[])
{
    if (!info)
        return paramErr;
    return convert(info->converter, false, source, sourceLength, output, outputSize,
                   flags, offsetCount, offsetsWritten, sourceRead, outputWritten);
}

OSStatus ConvertFromUnicodeToText(UnicodeToTextInfo info, ByteCount sourceLength,
                                  const UniChar source[], OptionBits flags,
                                  ItemCount offsetCount, const ByteOffset [],
                                  ItemCount *offsetsWritten, ByteOffset [],
                                  ByteCount outputSize, ByteCount *sourceRead,
                                  ByteCount *outputWritten, LogicalAddress output)
{
    if (!info)
        return paramErr;
    return convert(info->converter, true, source, sourceLength, output, outputSize,
                   flags, offsetCount, offsetsWritten, sourceRead, outputWritten);
}
