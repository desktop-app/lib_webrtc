// This file is part of Desktop App Toolkit,
// a set of libraries for developing nice desktop applications.
//
// For license and copyright information please follow this link:
// https://github.com/desktop-app/legal/blob/master/LEGAL
//
#pragma once

#include "webrtc/webrtc_create_adm.h"
#include "webrtc/webrtc_system_audio_capture.h"

#include <api/scoped_refptr.h>
#include <modules/audio_device/include/audio_device.h>

#include <memory>

namespace Webrtc::details {

class SystemAudioCaptureLinux final
	: public SystemAudioCapture
	, public webrtc::AudioTransport {
public:
	explicit SystemAudioCaptureLinux(SystemAudioSamplesCallback callback);
	~SystemAudioCaptureLinux() override;

	void start() override;
	void stop() override;

	[[nodiscard]] static bool IsSupported();

private:
	int32_t RecordedDataIsAvailable(
		const void *audioSamples,
		size_t nSamples,
		size_t nBytesPerSample,
		size_t nChannels,
		uint32_t samplesPerSec,
		uint32_t totalDelayMS,
		int32_t clockDrift,
		uint32_t currentMicLevel,
		bool keyPressed,
		uint32_t &newMicLevel) override;
	int32_t NeedMorePlayData(
		size_t nSamples,
		size_t nBytesPerSample,
		size_t nChannels,
		uint32_t samplesPerSec,
		void *audioSamples,
		size_t &nSamplesOut,
		int64_t *elapsed_time_ms,
		int64_t *ntp_time_ms) override;
	void PullRenderData(
		int bits_per_sample,
		int sample_rate,
		size_t number_of_channels,
		size_t number_of_frames,
		void *audio_data,
		int64_t *elapsed_time_ms,
		int64_t *ntp_time_ms) override;

	SystemAudioSamplesCallback _callback;
	std::unique_ptr<webrtc::TaskQueueFactory> _taskQueueFactory;
	AudioDeviceModulePtr _adm;

};

} // namespace Webrtc::details
