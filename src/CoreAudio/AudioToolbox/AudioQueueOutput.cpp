#include "AudioQueueOutput.h"
#include <CarbonCore/MacErrors.h>
#include <mach/mach_time.h>
#include <pulse/pulseaudio.h>
#include <atomic>
#include <thread>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>

extern "C" char*** _NSGetArgv();

namespace {
constexpr AudioQueuePropertyID currentDeviceProperty = 'aqcd';
constexpr AudioQueuePropertyID channelLayoutProperty = 'aqcl';
constexpr AudioQueueParameterID volumeParameter = 1;
thread_local AudioQueueOutput* callbackQueue = nullptr;

void destroyBuffer(AudioQueueBufferRef buffer)
{
	std::free(buffer->mAudioData);
	std::free(buffer->mPacketDescriptions);
	delete buffer;
}

template<typename Sample>
void applyVolume(void* data, UInt32 size, Float32 volume)
{
	auto samples = static_cast<Sample*>(data);
	for (UInt32 index = 0; index < size / sizeof(Sample); index++)
		samples[index] = static_cast<Sample>(samples[index] * static_cast<double>(volume));
}

OSStatus defaultOutputDevice(AudioDeviceID* device)
{
	UInt32 size = sizeof(*device);
	return AudioHardwareGetProperty(kAudioHardwarePropertyDefaultOutputDevice, &size, device);
}
}

struct AudioQueueOutput::Playback {
	pa_mainloop* loop = nullptr;
	pa_context* context = nullptr;
	pa_stream* stream = nullptr;
	std::atomic<bool> stopping{false};
	std::thread worker;
	AudioQueueOutput* owner = nullptr;

	// The Pulse stream also carries silence during underruns and pauses.
	// Only ranges filled from AudioQueue buffers advance its sample clock.
	struct SubmittedAudio {
		UInt64 start;
		UInt64 end;
		UInt64 generation;
	};
	std::deque<SubmittedAudio> submittedAudio;
	UInt64 streamFrames = 0;

	void updateClock(AudioQueueOutput& queue)
	{
		pa_usec_t time;
		if (pa_stream_get_time(stream, &time) < 0)
			return;
		UInt64 played = std::min<UInt64>(streamFrames,
			static_cast<UInt64>(time * (queue.m_format.mSampleRate / PA_USEC_PER_SEC)));

		std::lock_guard guard(queue.m_bufferLock);
		if (queue.m_paused)
			return;
		while (!submittedAudio.empty()) {
			auto& range = submittedAudio.front();
			if (range.generation != queue.m_timelineGeneration) {
				submittedAudio.pop_front();
				continue;
			}
			if (played <= range.start)
				break;
			UInt64 consumed = std::min(played, range.end);
			queue.m_sampleTime += consumed - range.start;
			if (consumed < range.end) {
				range.start = consumed;
				break;
			}
			submittedAudio.pop_front();
		}
	}

	~Playback()
	{
		if (worker.joinable()) {
			stopping.store(true);
			pa_mainloop_wakeup(loop);
			worker.join();
		}
		if (stream) {
			pa_stream_disconnect(stream);
			pa_stream_unref(stream);
		}
		if (context) {
			pa_context_disconnect(context);
			pa_context_unref(context);
		}
		if (loop)
			pa_mainloop_free(loop);
	}

	bool poll(int timeout = 100)
	{
		return pa_mainloop_prepare(loop, timeout) >= 0 &&
			pa_mainloop_poll(loop) >= 0 && pa_mainloop_dispatch(loop) >= 0;
	}

	bool open(AudioQueueOutput& queue)
	{
		const auto& format = queue.m_format;
		pa_sample_spec spec{};
		spec.rate = static_cast<uint32_t>(format.mSampleRate);
		spec.channels = format.mChannelsPerFrame;
		if (format.mFormatFlags & kAudioFormatFlagIsFloat)
			spec.format = PA_SAMPLE_FLOAT32NE;
		else if (format.mBitsPerChannel == 16)
			spec.format = PA_SAMPLE_S16NE;
		else
			spec.format = PA_SAMPLE_S32NE;

		loop = pa_mainloop_new();
		if (!loop)
			return false;
		const char* name = std::strrchr((*_NSGetArgv())[0], '/');
		name = name ? name + 1 : (*_NSGetArgv())[0];
		context = pa_context_new(pa_mainloop_get_api(loop), name);
		if (!context || pa_context_connect(context, nullptr, PA_CONTEXT_NOFLAGS, nullptr) < 0)
			return false;

		for (int attempt = 0; pa_context_get_state(context) != PA_CONTEXT_READY; attempt++) {
			if (attempt == 50 || !PA_CONTEXT_IS_GOOD(pa_context_get_state(context)) || !poll())
				return false;
		}
		stream = pa_stream_new(context, "Audio Queue", &spec, nullptr);
		if (!stream)
			return false;
		if (pa_stream_connect_playback(stream, nullptr, nullptr,
			pa_stream_flags_t(PA_STREAM_INTERPOLATE_TIMING | PA_STREAM_AUTO_TIMING_UPDATE),
			nullptr, nullptr) < 0)
			return false;
		for (int attempt = 0; pa_stream_get_state(stream) != PA_STREAM_READY; attempt++) {
			if (attempt == 50 || !PA_STREAM_IS_GOOD(pa_stream_get_state(stream)) || !poll())
				return false;
		}
		owner = &queue;
		pa_stream_set_write_callback(stream, write, this);
		worker = std::thread([this, &queue] {
			// The server may have requested its first buffer while open()
			// was pumping the main loop to finish connecting the stream.
			size_t writable = pa_stream_writable_size(stream);
			if (writable != static_cast<size_t>(-1) && writable)
				write(stream, writable, this);
			while (!stopping.load() && PA_STREAM_IS_GOOD(pa_stream_get_state(stream)) && poll(10))
				updateClock(queue);
		});
		return true;
	}

	static void write(pa_stream* stream, size_t length, void* context)
	{
		auto& playback = *static_cast<Playback*>(context);
		auto& queue = *playback.owner;
		while (length) {
			void* data = nullptr;
			size_t available = length;
			if (pa_stream_begin_write(stream, &data, &available) < 0)
				return;
			available -= available % queue.m_format.mBytesPerFrame;
			if (!available) {
				pa_stream_cancel_write(stream);
				return;
			}
			UInt64 generation;
			UInt64 audioFrames = queue.render(data, available, generation) / queue.m_format.mBytesPerFrame;
			if (pa_stream_write(stream, data, available, nullptr, 0, PA_SEEK_RELATIVE) < 0)
				return;
			if (audioFrames) {
				UInt64 first = playback.streamFrames;
				UInt64 last = first + audioFrames;
				auto& ranges = playback.submittedAudio;
				if (!ranges.empty() && ranges.back().end == first && ranges.back().generation == generation)
					ranges.back().end = last;
				else {
					try {
						ranges.push_back({first, last, generation});
					} catch (const std::bad_alloc&) {
						// Keep the stream running if its clock cannot track this range.
					}
				}
			}
			playback.streamFrames += available / queue.m_format.mBytesPerFrame;
			length -= available;
		}
	}
};

AudioQueueOutput::AudioQueueOutput(const AudioStreamBasicDescription *inFormat,
		AudioQueueOutputCallback inCallbackProc, void *inUserData, CFRunLoopRef inCallbackRunLoop,
		CFStringRef inCallbackRunLoopMode, UInt32 inFlags)
	: AudioQueue(inFormat, inUserData, inCallbackRunLoop, inCallbackRunLoopMode, inFlags),
	  m_callback(inCallbackProc)
{
}

AudioQueueOutput::~AudioQueueOutput()
{
	for (auto buffer : m_buffers)
		destroyBuffer(buffer);
}

OSStatus AudioQueueOutput::start(const AudioTimeStamp *inStartTime)
{
	if (inStartTime && inStartTime->mFlags)
		return unimpErr;
	if (callbackQueue == this)
		return paramErr;

	std::lock_guard deviceGuard(m_deviceLock);
	{
		std::lock_guard bufferGuard(m_bufferLock);
		m_paused = false;
		m_draining = false;
	}
	if (m_playback)
		return noErr;
	try {
		auto playback = std::make_unique<Playback>();
		if (!playback->open(*this))
			return kAudioHardwareNotRunningError;
		m_playback = std::move(playback);
	} catch (const std::bad_alloc&) {
		return memFullErr;
	} catch (const std::system_error&) {
		return kAudioHardwareNotRunningError;
	}
	return noErr;
}

OSStatus AudioQueueOutput::prime(UInt32 frames, UInt32* prepared)
{
	if (prepared) {
		std::lock_guard guard(m_bufferLock);
		UInt64 available = 0;
		for (const auto& pending : m_pending)
			available += (pending.buffer->mAudioDataByteSize - pending.offset) / m_format.mBytesPerFrame;
		*prepared = frames ? std::min<UInt64>(available, frames) : std::min<UInt64>(available, UINT32_MAX);
	}
	return noErr;
}

OSStatus AudioQueueOutput::flush()
{
	// Linear PCM has no decoder state to flush.
	return noErr;
}

OSStatus AudioQueueOutput::stop(Boolean immediate)
{
	if (!immediate) {
		std::lock_guard guard(m_bufferLock);
		m_draining = true;
		m_paused = false;
		return noErr;
	}
	if (callbackQueue == this)
		return paramErr;
	std::lock_guard guard(m_deviceLock);
	m_playback.reset();
	return reset();
}

OSStatus AudioQueueOutput::pause()
{
	std::lock_guard guard(m_bufferLock);
	m_paused = true;
	return noErr;
}

OSStatus AudioQueueOutput::reset()
{
	std::lock_guard guard(m_bufferLock);
	m_pending.clear();
	m_sampleTime = 0;
	++m_timelineGeneration;
	m_draining = false;
	return noErr;
}

OSStatus AudioQueueOutput::dispose(Boolean immediate)
{
	if (!immediate)
		return unimpErr;
	OSStatus status = stop(true);
	if (!status)
		delete this;
	return status;
}

OSStatus AudioQueueOutput::allocateBuffer(UInt32 byteSize, UInt32 packetCapacity, AudioQueueBufferRef* outBuffer)
{
	if (!outBuffer)
		return paramErr;
	*outBuffer = nullptr;
	if (!byteSize || packetCapacity > SIZE_MAX / sizeof(AudioStreamPacketDescription))
		return paramErr;

	std::unique_ptr<AudioQueueBuffer, decltype(&destroyBuffer)> buffer(
		new (std::nothrow) AudioQueueBuffer{byteSize, nullptr, 0, nullptr, packetCapacity, nullptr, 0},
		destroyBuffer);
	if (!buffer)
		return memFullErr;
	buffer->mAudioData = std::malloc(byteSize);
	if (packetCapacity)
		buffer->mPacketDescriptions = static_cast<AudioStreamPacketDescription*>(
			std::calloc(packetCapacity, sizeof(AudioStreamPacketDescription)));
	if (!buffer->mAudioData || (packetCapacity && !buffer->mPacketDescriptions))
		return memFullErr;

	std::lock_guard guard(m_bufferLock);
	try {
		m_buffers.insert(buffer.get());
	} catch (const std::bad_alloc&) {
		return memFullErr;
	}
	*outBuffer = buffer.release();
	return noErr;
}

OSStatus AudioQueueOutput::freeBuffer(AudioQueueBufferRef buffer)
{
	std::lock_guard guard(m_bufferLock);
	if (std::any_of(m_pending.begin(), m_pending.end(),
		[buffer](const PendingBuffer& pending) { return pending.buffer == buffer; }))
		return paramErr;
	if (!m_buffers.erase(buffer))
		return paramErr;
	destroyBuffer(buffer);
	return noErr;
}

OSStatus AudioQueueOutput::enqueueBuffer(AudioQueueBufferRef buffer, UInt32 packetCount,
		const AudioStreamPacketDescription* packetDescriptions)
{
	std::lock_guard guard(m_bufferLock);
	if (!m_buffers.count(buffer) || !buffer->mAudioDataByteSize ||
		buffer->mAudioDataByteSize > buffer->mAudioDataBytesCapacity ||
		buffer->mAudioDataByteSize % m_format.mBytesPerFrame)
		return paramErr;
	if (m_draining || std::any_of(m_pending.begin(), m_pending.end(),
		[buffer](const PendingBuffer& pending) { return pending.buffer == buffer; }))
		return paramErr;
	if (packetCount || packetDescriptions)
		return unimpErr;
	try {
		m_pending.push_back({buffer, 0});
	} catch (const std::bad_alloc&) {
		return memFullErr;
	}
	return noErr;
}

OSStatus AudioQueueOutput::getCurrentTime(AudioTimeStamp* stamp, Boolean* discontinuity)
{
	if (!stamp)
		return paramErr;
	std::lock_guard guard(m_bufferLock);
	*stamp = {};
	stamp->mSampleTime = m_sampleTime;
	stamp->mHostTime = mach_absolute_time();
	stamp->mFlags = kAudioTimeStampSampleTimeValid | kAudioTimeStampHostTimeValid;
	if (discontinuity)
		*discontinuity = false;
	return noErr;
}

OSStatus AudioQueueOutput::getParameter(AudioQueueParameterID property, AudioQueueParameterValue* value)
{
	if (property != volumeParameter || !value)
		return paramErr;
	std::lock_guard guard(m_bufferLock);
	*value = m_volume;
	return noErr;
}

OSStatus AudioQueueOutput::setParameter(AudioQueueParameterID property, AudioQueueParameterValue value)
{
	if (property != volumeParameter || !(value >= 0 && value <= 1))
		return paramErr;
	std::lock_guard guard(m_bufferLock);
	m_volume = value;
	return noErr;
}

OSStatus AudioQueueOutput::setProperty(AudioQueuePropertyID property, const void* data, UInt32 size)
{
	if (!data)
		return paramErr;
	if (property == channelLayoutProperty) {
		if (size < offsetof(AudioChannelLayout, mChannelDescriptions))
			return paramErr;
		auto layout = static_cast<const AudioChannelLayout*>(data);
		if (layout->mNumberChannelDescriptions >
			(size - offsetof(AudioChannelLayout, mChannelDescriptions)) / sizeof(AudioChannelDescription))
			return paramErr;
		// The interleaved channels already reach the HAL in stream order.
		return noErr;
	}
	if (property != currentDeviceProperty || size != sizeof(CFStringRef))
		return unimpErr;
	if (callbackQueue == this)
		return paramErr;
	std::lock_guard guard(m_deviceLock);
	if (m_playback)
		return paramErr;

	AudioDeviceID defaultDevice;
	OSStatus status = defaultOutputDevice(&defaultDevice);
	if (status)
		return status;
	CFStringRef uid = *static_cast<const CFStringRef*>(data);
	if (uid) {
		CFStringRef deviceUID = nullptr;
		UInt32 uidSize = sizeof(deviceUID);
		status = AudioDeviceGetProperty(defaultDevice, 0, false,
			kAudioDevicePropertyDeviceUID, &uidSize, &deviceUID);
		if (status)
			return status;
		bool matches = deviceUID && CFEqual(uid, deviceUID);
		if (deviceUID)
			CFRelease(deviceUID);
		if (!matches)
			return kAudioHardwareBadDeviceError;
	}
	return noErr;
}

UInt32 AudioQueueOutput::render(void* data, UInt32 byteCount, UInt64& generation)
{
	auto& queue = *this;
	auto bytes = static_cast<unsigned char*>(data);
	std::memset(bytes, 0, byteCount);
	UInt32 offset = 0;
	std::unique_lock guard(queue.m_bufferLock);
	generation = queue.m_timelineGeneration;
	while (generation == queue.m_timelineGeneration && !queue.m_paused && !queue.m_pending.empty() && offset < byteCount) {
		auto& pending = queue.m_pending.front();
		UInt32 remaining = pending.buffer->mAudioDataByteSize - pending.offset;
		UInt32 count = std::min(remaining, byteCount - offset);
		count -= count % queue.m_format.mBytesPerFrame;
		if (!count)
			break;
		std::memcpy(bytes + offset, static_cast<unsigned char*>(pending.buffer->mAudioData) + pending.offset, count);
		if (queue.m_volume != 1) {
			if (queue.m_format.mFormatFlags & kAudioFormatFlagIsFloat)
				applyVolume<Float32>(bytes + offset, count, queue.m_volume);
			else if (queue.m_format.mBitsPerChannel == 16)
				applyVolume<SInt16>(bytes + offset, count, queue.m_volume);
			else
				applyVolume<SInt32>(bytes + offset, count, queue.m_volume);
		}
		offset += count;
		pending.offset += count;
		if (pending.offset == pending.buffer->mAudioDataByteSize) {
			auto completed = pending.buffer;
			queue.m_pending.pop_front();
			if (!queue.m_draining) {
				guard.unlock();
				callbackQueue = &queue;
				queue.m_callback(queue.m_userData, &queue, completed);
				callbackQueue = nullptr;
				guard.lock();
			}
		}
	}
	return offset;
}

OSStatus AudioQueueOutput::setOfflineRenderFormat(const AudioStreamBasicDescription *inFormat,
		const AudioChannelLayout *inLayout)
{
	return unimpErr;
}

OSStatus AudioQueueOutput::offlineRender(const AudioTimeStamp *inTimestamp, AudioQueueBufferRef ioBuffer,
		UInt32 inNumberFrames)
{
	return unimpErr;
}

OSStatus AudioQueueOutput::create(const AudioStreamBasicDescription *format,
		AudioQueueOutputCallback callback, void *userData, CFRunLoopRef runLoop, CFStringRef runLoopMode,
		UInt32 flags, AudioQueueOutput** outQueue)
{
	if (!outQueue)
		return paramErr;
	*outQueue = nullptr;
	if (!format || !callback || !(format->mSampleRate >= 1 && format->mSampleRate <= PA_RATE_MAX))
		return paramErr;
	if (runLoop || flags)
		return unimpErr;
	bool floatingPoint = format->mFormatFlags & kAudioFormatFlagIsFloat;
	bool signedInteger = format->mFormatFlags & kAudioFormatFlagIsSignedInteger;
	bool nativeEndian = (format->mFormatFlags & kAudioFormatFlagIsBigEndian) == kAudioFormatFlagsNativeEndian;
	bool supportedSamples = floatingPoint ? format->mBitsPerChannel == 32 :
		signedInteger && (format->mBitsPerChannel == 16 || format->mBitsPerChannel == 32);
	if (format->mFormatID != kAudioFormatLinearPCM || format->mFormatFlags & kAudioFormatFlagIsNonInterleaved ||
		!supportedSamples || !nativeEndian || !format->mChannelsPerFrame || format->mChannelsPerFrame > PA_CHANNELS_MAX ||
		format->mFramesPerPacket != 1 ||
		format->mBytesPerFrame != format->mChannelsPerFrame * (format->mBitsPerChannel / 8))
		return kAudioDeviceUnsupportedFormatError;
	try {
		*outQueue = new AudioQueueOutput(format, callback, userData, runLoop, runLoopMode, flags);
	} catch (const std::bad_alloc&) {
		return memFullErr;
	}
	return noErr;
}
