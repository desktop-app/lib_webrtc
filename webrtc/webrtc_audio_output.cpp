// This file is part of Desktop App Toolkit,
// a set of libraries for developing nice desktop applications.
//
// For license and copyright information please follow this link:
// https://github.com/desktop-app/legal/blob/master/LEGAL
//
#include "webrtc/webrtc_audio_output.h"

#include "webrtc/webrtc_create_adm.h"

#include <api/task_queue/default_task_queue_factory.h>
#include <modules/audio_device/include/audio_device_defines.h>
#include <modules/audio_device/include/audio_device.h>

namespace Webrtc {

class AudioOutput::Impl final : public webrtc::AudioTransport {
public:
	explicit Impl(Pull pull);

	void setDeviceId(const DeviceResolvedId &deviceId);
	void stop();

private:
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

	Pull _pull;
	std::unique_ptr<webrtc::TaskQueueFactory> _taskQueueFactory;
	AudioDeviceModulePtr _adm;
	Fn<void(DeviceResolvedId)> _setDeviceIdCallback;

};

AudioOutput::Impl::Impl(Pull pull)
: _pull(std::move(pull))
, _taskQueueFactory(webrtc::CreateDefaultTaskQueueFactory()) {
	_adm = CreateAudioDeviceModule(
		_taskQueueFactory.get(),
		[=](Fn<void(DeviceResolvedId)> setDeviceIdCallback) {
			_setDeviceIdCallback = std::move(setDeviceIdCallback);
		});
	if (_adm) {
		_adm->RegisterAudioCallback(this);
	}
}

void AudioOutput::Impl::setDeviceId(const DeviceResolvedId &deviceId) {
	if (!_adm) {
		return;
	}
	_setDeviceIdCallback(deviceId);
	if (_adm->Playing()) {
		_adm->SetPlayoutDevice(0);
	} else if (_adm->InitPlayout() == 0) {
		_adm->StartPlayout();
	}
}

void AudioOutput::Impl::stop() {
	if (!_adm) {
		return;
	}
	_adm->StopPlayout();
	_adm->RegisterAudioCallback(nullptr);
	_adm->Terminate();
	_adm = nullptr;
}

int32_t AudioOutput::Impl::NeedMorePlayData(
		size_t nSamples,
		size_t nBytesPerSample,
		size_t nChannels,
		uint32_t samplesPerSec,
		void *audioSamples,
		size_t &nSamplesOut,
		int64_t *elapsed_time_ms,
		int64_t *ntp_time_ms) {
	_pull(
		static_cast<int16*>(audioSamples),
		int(nSamples),
		int(nChannels));
	nSamplesOut = nSamples * nChannels;
	*elapsed_time_ms = -1;
	*ntp_time_ms = -1;
	return 0;
}

void AudioOutput::Impl::PullRenderData(
		int bits_per_sample,
		int sample_rate,
		size_t number_of_channels,
		size_t number_of_frames,
		void *audio_data,
		int64_t *elapsed_time_ms,
		int64_t *ntp_time_ms) {
}

AudioOutput::AudioOutput(
	rpl::producer<DeviceResolvedId> deviceId,
	Pull pull)
: _impl(std::move(pull)) {
	std::move(
		deviceId
	) | rpl::on_next([=](const DeviceResolvedId &id) {
		_impl.with([=](Impl &impl) { impl.setDeviceId(id); });
	}, _lifetime);
}

AudioOutput::~AudioOutput() {
	_lifetime.destroy();
	_impl.with_sync([](Impl &impl) { impl.stop(); });
}

} // namespace Webrtc
