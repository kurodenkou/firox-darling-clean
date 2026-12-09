#ifndef AUDIOQUEUEOUTPUT_H
#define	AUDIOQUEUEOUTPUT_H
#include "AudioQueueBase.h"
#include <CoreAudio/AudioHardware.h>
#include <deque>
#include <memory>
#include <mutex>
#include <unordered_set>

class AudioQueueOutput : public AudioQueue
{
public:
	AudioQueueOutput(const AudioStreamBasicDescription *inFormat,
			AudioQueueOutputCallback inCallbackProc,
		void *inUserData, CFRunLoopRef inCallbackRunLoop,
		CFStringRef inCallbackRunLoopMode, UInt32 inFlags);
	
	virtual ~AudioQueueOutput();
	
	virtual OSStatus start(const AudioTimeStamp *inStartTime) override;
	virtual OSStatus prime(UInt32 inNumberOfFramesToPrepare, UInt32 *outNumberOfFramesPrepared) override;
	virtual OSStatus flush() override;
	virtual OSStatus stop(Boolean inImmediate) override;
	virtual OSStatus pause() override;
	virtual OSStatus reset() override;
	
	virtual OSStatus setOfflineRenderFormat(const AudioStreamBasicDescription *inFormat, const AudioChannelLayout *inLayout) override;
	virtual OSStatus offlineRender(const AudioTimeStamp *inTimestamp, AudioQueueBufferRef ioBuffer, UInt32 inNumberFrames) override;
	
	virtual OSStatus dispose(Boolean inImmediate) override;
	OSStatus allocateBuffer(UInt32 byteSize, UInt32 packetCapacity, AudioQueueBufferRef* outBuffer);
	OSStatus freeBuffer(AudioQueueBufferRef buffer);
	OSStatus enqueueBuffer(AudioQueueBufferRef buffer, UInt32 packetCount,
		const AudioStreamPacketDescription* packetDescriptions);
	OSStatus getCurrentTime(AudioTimeStamp* stamp, Boolean* discontinuity);
	OSStatus getParameter(AudioQueueParameterID property, AudioQueueParameterValue* value) override;
	OSStatus setParameter(AudioQueueParameterID property, AudioQueueParameterValue value) override;
	OSStatus setProperty(AudioQueuePropertyID property, const void* data, UInt32 size) override;
	
	static OSStatus create(const AudioStreamBasicDescription *inFormat,
			AudioQueueOutputCallback inCallbackProc,
		void *inUserData, CFRunLoopRef inCallbackRunLoop,
		CFStringRef inCallbackRunLoopMode, UInt32 inFlags,
			AudioQueueOutput** newQueue);
private:
	struct PendingBuffer {
		AudioQueueBufferRef buffer;
		UInt32 offset;
	};
	struct Playback;
	UInt32 render(void* data, UInt32 byteCount, UInt64& generation);

	AudioQueueOutputCallback m_callback;
	std::mutex m_deviceLock;
	std::mutex m_bufferLock;
	std::unordered_set<AudioQueueBufferRef> m_buffers;
	std::deque<PendingBuffer> m_pending;
	std::unique_ptr<Playback> m_playback;
	Float64 m_sampleTime = 0;
	UInt64 m_timelineGeneration = 0;
	Float32 m_volume = 1;
	bool m_paused = false;
	bool m_draining = false;
};

#endif	/* AUDIOQUEUEOUTPUT_H */

