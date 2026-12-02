// This file is part of Desktop App Toolkit,
// a set of libraries for developing nice desktop applications.
//
// For license and copyright information please follow this link:
// https://github.com/desktop-app/legal/blob/master/LEGAL
//
#include "webrtc/platform/linux/webrtc_system_audio_capture_linux.h"

#include "webrtc/platform/linux/webrtc_loopback_adm_linux.h"

#include <api/task_queue/default_task_queue_factory.h>

#include <utility>
#include <vector>

namespace Webrtc::details {

SystemAudioCaptureLinux::SystemAudioCaptureLinux(
		SystemAudioSamplesCallback callback)
: _callback(std::move(callback))
, _taskQueueFactory(webrtc::CreateDefaultTaskQueueFactory())
, _adm(CreateLoopbackAudioDeviceModule(_taskQueueFactory.get())) {
}

SystemAudioCaptureLinux::~SystemAudioCaptureLinux() {
	stop();
	if (_adm) {
		_adm->Terminate();
	}
}

void SystemAudioCaptureLinux::start() {
	if (!_adm) {
		return;
	}
	_adm->RegisterAudioCallback(this);
	if (_adm->InitRecording() == 0) {
		_adm->StartRecording();
	}
}

void SystemAudioCaptureLinux::stop() {
	if (!_adm) {
		return;
	}
	_adm->StopRecording();
	_adm->RegisterAudioCallback(nullptr);
}

bool SystemAudioCaptureLinux::IsSupported() {
	return AudioDeviceLoopbackLinux::IsSupported();
}

int32_t SystemAudioCaptureLinux::RecordedDataIsAvailable(
		const void *audioSamples,
		size_t nSamples,
		size_t nBytesPerSample,
		size_t nChannels,
		uint32_t samplesPerSec,
		uint32_t totalDelayMS,
		int32_t clockDrift,
		uint32_t currentMicLevel,
		bool keyPressed,
		uint32_t &newMicLevel) {
	const auto bytes = static_cast<const uint8_t*>(audioSamples);
	_callback(std::vector<uint8_t>(bytes, bytes + nSamples * nBytesPerSample));
	newMicLevel = currentMicLevel;
	return 0;
}

int32_t SystemAudioCaptureLinux::NeedMorePlayData(
		size_t nSamples,
		size_t nBytesPerSample,
		size_t nChannels,
		uint32_t samplesPerSec,
		void *audioSamples,
		size_t &nSamplesOut,
		int64_t *elapsed_time_ms,
		int64_t *ntp_time_ms) {
	nSamplesOut = 0;
	return 0;
}

void SystemAudioCaptureLinux::PullRenderData(
		int bits_per_sample,
		int sample_rate,
		size_t number_of_channels,
		size_t number_of_frames,
		void *audio_data,
		int64_t *elapsed_time_ms,
		int64_t *ntp_time_ms) {
}

} // namespace Webrtc::details
