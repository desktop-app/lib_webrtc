// This file is part of Desktop App Toolkit,
// a set of libraries for developing nice desktop applications.
//
// For license and copyright information please follow this link:
// https://github.com/desktop-app/legal/blob/master/LEGAL
//
#include "webrtc/platform/linux/webrtc_loopback_adm_linux.h"

#include "base/platform/linux/base_linux_library.h"
#include "webrtc/webrtc_environment.h"

#include <al.h>
#include <alc.h>

#include <api/environment/environment_factory.h>
#include <rtc_base/logging.h>

#include <pulse/pulseaudio.h>

#include <unistd.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <climits>
#include <cstring>
#include <string>
#include <vector>

namespace Webrtc::details {
namespace {

constexpr auto kFrequency = 48000;
constexpr auto kChannels = 2;
constexpr auto kFrameBytes = kChannels * int(sizeof(int16_t));
constexpr auto kPartFrames = kFrequency / 100;
constexpr auto kPartSamples = kPartFrames * kChannels;
constexpr auto kQueueSamples = kPartSamples * 10;

decltype(&::pa_threaded_mainloop_new) pa_threaded_mainloop_new;
decltype(&::pa_threaded_mainloop_free) pa_threaded_mainloop_free;
decltype(&::pa_threaded_mainloop_start) pa_threaded_mainloop_start;
decltype(&::pa_threaded_mainloop_stop) pa_threaded_mainloop_stop;
decltype(&::pa_threaded_mainloop_lock) pa_threaded_mainloop_lock;
decltype(&::pa_threaded_mainloop_unlock) pa_threaded_mainloop_unlock;
decltype(&::pa_threaded_mainloop_get_api) pa_threaded_mainloop_get_api;
decltype(&::pa_context_new) pa_context_new;
decltype(&::pa_context_unref) pa_context_unref;
decltype(&::pa_context_connect) pa_context_connect;
decltype(&::pa_context_disconnect) pa_context_disconnect;
decltype(&::pa_context_get_state) pa_context_get_state;
decltype(&::pa_context_set_state_callback) pa_context_set_state_callback;
decltype(&::pa_context_set_subscribe_callback)
	pa_context_set_subscribe_callback;
decltype(&::pa_context_subscribe) pa_context_subscribe;
decltype(&::pa_context_get_sink_info_by_name)
	pa_context_get_sink_info_by_name;
decltype(&::pa_context_get_sink_input_info) pa_context_get_sink_input_info;
decltype(&::pa_context_get_sink_input_info_list)
	pa_context_get_sink_input_info_list;
decltype(&::pa_context_get_client_info) pa_context_get_client_info;
decltype(&::pa_operation_unref) pa_operation_unref;
decltype(&::pa_stream_new) pa_stream_new;
decltype(&::pa_stream_unref) pa_stream_unref;
decltype(&::pa_stream_set_monitor_stream) pa_stream_set_monitor_stream;
decltype(&::pa_stream_set_state_callback) pa_stream_set_state_callback;
decltype(&::pa_stream_set_read_callback) pa_stream_set_read_callback;
decltype(&::pa_stream_connect_record) pa_stream_connect_record;
decltype(&::pa_stream_disconnect) pa_stream_disconnect;
decltype(&::pa_stream_get_state) pa_stream_get_state;
decltype(&::pa_stream_get_device_name) pa_stream_get_device_name;
decltype(&::pa_stream_peek) pa_stream_peek;
decltype(&::pa_stream_drop) pa_stream_drop;
decltype(&::pa_proplist_gets) pa_proplist_gets;
decltype(&::pa_get_binary_name) pa_get_binary_name;

struct Input {
	uint32_t index = PA_INVALID_INDEX;
	uint32_t client = PA_INVALID_INDEX;
	pa_stream *stream = nullptr;
	std::vector<int16_t> queue;
	bool ready = false;
};

[[nodiscard]] bool Resolve() {
	static const auto Result = [] {
		const auto lib = base::Platform::LoadLibrary(
			"libpulse.so.0",
			RTLD_NODELETE);
		return lib
			&& LOAD_LIBRARY_SYMBOL(lib, pa_threaded_mainloop_new)
			&& LOAD_LIBRARY_SYMBOL(lib, pa_threaded_mainloop_free)
			&& LOAD_LIBRARY_SYMBOL(lib, pa_threaded_mainloop_start)
			&& LOAD_LIBRARY_SYMBOL(lib, pa_threaded_mainloop_stop)
			&& LOAD_LIBRARY_SYMBOL(lib, pa_threaded_mainloop_lock)
			&& LOAD_LIBRARY_SYMBOL(lib, pa_threaded_mainloop_unlock)
			&& LOAD_LIBRARY_SYMBOL(lib, pa_threaded_mainloop_get_api)
			&& LOAD_LIBRARY_SYMBOL(lib, pa_context_new)
			&& LOAD_LIBRARY_SYMBOL(lib, pa_context_unref)
			&& LOAD_LIBRARY_SYMBOL(lib, pa_context_connect)
			&& LOAD_LIBRARY_SYMBOL(lib, pa_context_disconnect)
			&& LOAD_LIBRARY_SYMBOL(lib, pa_context_get_state)
			&& LOAD_LIBRARY_SYMBOL(lib, pa_context_set_state_callback)
			&& LOAD_LIBRARY_SYMBOL(lib, pa_context_set_subscribe_callback)
			&& LOAD_LIBRARY_SYMBOL(lib, pa_context_subscribe)
			&& LOAD_LIBRARY_SYMBOL(lib, pa_context_get_sink_info_by_name)
			&& LOAD_LIBRARY_SYMBOL(lib, pa_context_get_sink_input_info)
			&& LOAD_LIBRARY_SYMBOL(lib, pa_context_get_sink_input_info_list)
			&& LOAD_LIBRARY_SYMBOL(lib, pa_context_get_client_info)
			&& LOAD_LIBRARY_SYMBOL(lib, pa_operation_unref)
			&& LOAD_LIBRARY_SYMBOL(lib, pa_stream_new)
			&& LOAD_LIBRARY_SYMBOL(lib, pa_stream_unref)
			&& LOAD_LIBRARY_SYMBOL(lib, pa_stream_set_monitor_stream)
			&& LOAD_LIBRARY_SYMBOL(lib, pa_stream_set_state_callback)
			&& LOAD_LIBRARY_SYMBOL(lib, pa_stream_set_read_callback)
			&& LOAD_LIBRARY_SYMBOL(lib, pa_stream_connect_record)
			&& LOAD_LIBRARY_SYMBOL(lib, pa_stream_disconnect)
			&& LOAD_LIBRARY_SYMBOL(lib, pa_stream_get_state)
			&& LOAD_LIBRARY_SYMBOL(lib, pa_stream_get_device_name)
			&& LOAD_LIBRARY_SYMBOL(lib, pa_stream_peek)
			&& LOAD_LIBRARY_SYMBOL(lib, pa_stream_drop)
			&& LOAD_LIBRARY_SYMBOL(lib, pa_proplist_gets)
			&& LOAD_LIBRARY_SYMBOL(lib, pa_get_binary_name);
	}();
	return Result;
}

void LogFailed(const char *stage) {
	RTC_LOG(LS_ERROR) << "Loopback ADM Linux: " << stage << " failed.";
}

void Send(pa_operation *operation, const char *stage) {
	if (operation) {
		pa_operation_unref(operation);
	} else {
		LogFailed(stage);
	}
}

void ReleaseStream(pa_stream *stream) {
	if (!stream) {
		return;
	}
	pa_stream_set_state_callback(stream, nullptr, nullptr);
	pa_stream_set_read_callback(stream, nullptr, nullptr);
	pa_stream_disconnect(stream);
	pa_stream_unref(stream);
}

[[nodiscard]] bool Audible(const pa_cvolume &volume) {
	return std::any_of(
		volume.values,
		volume.values + volume.channels,
		[](pa_volume_t value) { return value != PA_VOLUME_MUTED; });
}

enum class Owner {
	Unknown,
	Own,
	Foreign,
};

[[nodiscard]] Owner ProcessOwner(const pa_proplist *properties) {
	static const auto binary = [] {
		auto result = std::array<char, PATH_MAX>();
		return pa_get_binary_name(result.data(), result.size())
			? std::string(result.data())
			: std::string();
	}();
	const auto value = pa_proplist_gets(
		properties,
		PA_PROP_APPLICATION_PROCESS_ID);
	if (!value) {
		return Owner::Unknown;
	}
	const auto end = value + std::strlen(value);
	auto pid = pid_t();
	const auto parsed = std::from_chars(value, end, pid);
	if (parsed.ec != std::errc() || parsed.ptr != end || pid <= 0) {
		return Owner::Unknown;
	} else if (pid != getpid()) {
		return Owner::Foreign;
	}
	const auto name = pa_proplist_gets(
		properties,
		PA_PROP_APPLICATION_PROCESS_BINARY);
	if (!name || !*name || binary.empty()) {
		return Owner::Unknown;
	}
	return (binary == name) ? Owner::Own : Owner::Foreign;
}

void Push(Input &input, const void *data, size_t bytes) {
	const auto samples = static_cast<const int16_t*>(data);
	const auto count = int(bytes / kFrameBytes) * kChannels;
	if (samples) {
		input.queue.insert(end(input.queue), samples, samples + count);
	} else {
		input.queue.resize(input.queue.size() + count);
	}
}

[[nodiscard]] std::string ToLower(std::string value) {
	for (auto &ch : value) {
		ch = char(std::tolower(static_cast<unsigned char>(ch)));
	}
	return value;
}

[[nodiscard]] bool LooksLikeLoopbackDevice(const std::string &id) {
	const auto lower = ToLower(id);
	return (lower.find("monitor") != std::string::npos)
		|| (lower.find("loopback") != std::string::npos)
		|| (lower.find("stereo mix") != std::string::npos)
		|| (lower.find("what u hear") != std::string::npos);
}

} // namespace

class AudioDeviceLoopbackLinux::Capture final {
public:
	explicit Capture(not_null<webrtc::AudioDeviceBuffer*> buffer);
	~Capture();

private:
	using Inputs = std::vector<Input>;

	static void SinkInfo(
		pa_context *context,
		const pa_sink_info *info,
		int eol,
		void *that);
	static void SinkInputInfo(
		pa_context *context,
		const pa_sink_input_info *info,
		int eol,
		void *that);
	static void ClientInfo(
		pa_context *context,
		const pa_client_info *info,
		int eol,
		void *that);
	static void StreamState(pa_stream *stream, void *that);
	static void StreamRead(pa_stream *stream, size_t bytes, void *that);

	void contextStateChanged();
	void connected();
	void eventReceived(pa_subscription_event_type_t type, uint32_t index);
	void sinkReceived(const pa_sink_info *info);
	void sinkInputReceived(const pa_sink_input_info &info);
	void clientReceived(const pa_client_info &info);
	void streamStateChanged(pa_stream *stream);
	void streamReadable(pa_stream *stream);
	[[nodiscard]] pa_stream *record(uint32_t input);
	void untrack(Inputs::iterator i);
	void deliver();

	const not_null<webrtc::AudioDeviceBuffer*> _buffer;
	pa_threaded_mainloop *_loop = nullptr;
	pa_context *_context = nullptr;
	pa_stream *_hold = nullptr;
	uint32_t _sink = PA_INVALID_INDEX;
	std::string _monitor;
	Inputs _inputs;
	std::array<int32_t, kPartSamples> _mix = {};
	std::array<int16_t, kPartSamples> _part = {};

};

AudioDeviceLoopbackLinux::Capture::Capture(
		not_null<webrtc::AudioDeviceBuffer*> buffer)
: _buffer(buffer) {
	if (!Resolve()) {
		LogFailed("Loading libpulse");
		return;
	}
	_loop = pa_threaded_mainloop_new();
	if (!_loop) {
		LogFailed("Creating the loop");
		return;
	}
	_context = pa_context_new(
		pa_threaded_mainloop_get_api(_loop),
		"Telegram Desktop");
	if (!_context) {
		LogFailed("Creating the context");
		return;
	}
	pa_context_set_state_callback(_context, [](pa_context*, void *that) {
		static_cast<Capture*>(that)->contextStateChanged();
	}, this);
	if (pa_context_connect(
			_context,
			nullptr,
			PA_CONTEXT_NOAUTOSPAWN,
			nullptr) < 0) {
		LogFailed("Connecting");
	} else if (pa_threaded_mainloop_start(_loop) < 0) {
		LogFailed("Starting the loop");
	}
}

AudioDeviceLoopbackLinux::Capture::~Capture() {
	if (!_loop) {
		return;
	}
	pa_threaded_mainloop_lock(_loop);
	ReleaseStream(_hold);
	for (const auto &input : _inputs) {
		ReleaseStream(input.stream);
	}
	if (_context) {
		pa_context_set_state_callback(_context, nullptr, nullptr);
		pa_context_set_subscribe_callback(_context, nullptr, nullptr);
		pa_context_disconnect(_context);
		pa_context_unref(_context);
	}
	pa_threaded_mainloop_unlock(_loop);
	pa_threaded_mainloop_stop(_loop);
	pa_threaded_mainloop_free(_loop);
}

void AudioDeviceLoopbackLinux::Capture::SinkInfo(
		pa_context *context,
		const pa_sink_info *info,
		int eol,
		void *that) {
	if (eol <= 0) {
		static_cast<Capture*>(that)->sinkReceived(info);
	}
}

void AudioDeviceLoopbackLinux::Capture::SinkInputInfo(
		pa_context *context,
		const pa_sink_input_info *info,
		int eol,
		void *that) {
	if (!eol && info) {
		static_cast<Capture*>(that)->sinkInputReceived(*info);
	}
}

void AudioDeviceLoopbackLinux::Capture::ClientInfo(
		pa_context *context,
		const pa_client_info *info,
		int eol,
		void *that) {
	if (!eol && info) {
		static_cast<Capture*>(that)->clientReceived(*info);
	}
}

void AudioDeviceLoopbackLinux::Capture::StreamState(
		pa_stream *stream,
		void *that) {
	static_cast<Capture*>(that)->streamStateChanged(stream);
}

void AudioDeviceLoopbackLinux::Capture::StreamRead(
		pa_stream *stream,
		size_t bytes,
		void *that) {
	static_cast<Capture*>(that)->streamReadable(stream);
}

void AudioDeviceLoopbackLinux::Capture::contextStateChanged() {
	const auto state = pa_context_get_state(_context);
	if (state == PA_CONTEXT_READY) {
		connected();
	} else if (state == PA_CONTEXT_FAILED) {
		LogFailed("Connection");
	}
}

void AudioDeviceLoopbackLinux::Capture::connected() {
	pa_context_set_subscribe_callback(_context, [](
			pa_context*,
			pa_subscription_event_type_t type,
			uint32_t index,
			void *that) {
		static_cast<Capture*>(that)->eventReceived(type, index);
	}, this);
	Send(pa_context_subscribe(
		_context,
		PA_SUBSCRIPTION_MASK_SINK_INPUT,
		nullptr,
		nullptr), "Subscribing");
	Send(pa_context_get_sink_info_by_name(
		_context,
		"@DEFAULT_SINK@",
		SinkInfo,
		this), "Querying the default sink");
}

void AudioDeviceLoopbackLinux::Capture::eventReceived(
		pa_subscription_event_type_t type,
		uint32_t index) {
	const auto kind = (type & PA_SUBSCRIPTION_EVENT_TYPE_MASK);
	if (_sink == PA_INVALID_INDEX) {
		return;
	} else if (kind != PA_SUBSCRIPTION_EVENT_REMOVE) {
		Send(pa_context_get_sink_input_info(
			_context,
			index,
			SinkInputInfo,
			this), "Querying a sink input");
		return;
	}
	const auto i = ranges::find(_inputs, index, &Input::index);
	if (i != end(_inputs)) {
		untrack(i);
	}
}

void AudioDeviceLoopbackLinux::Capture::sinkReceived(
		const pa_sink_info *info) {
	if (!info
		|| info->index == PA_INVALID_INDEX
		|| info->monitor_source == PA_INVALID_INDEX
		|| !info->monitor_source_name
		|| !*info->monitor_source_name) {
		LogFailed("Finding the default sink monitor");
		return;
	}
	_sink = info->index;
	_monitor = info->monitor_source_name;

	// Keeps the sink at low latency, or a new input's first buffer is lost.
	_hold = record(PA_INVALID_INDEX);

	Send(pa_context_get_sink_input_info_list(
		_context,
		SinkInputInfo,
		this), "Listing sink inputs");
}

void AudioDeviceLoopbackLinux::Capture::sinkInputReceived(
		const pa_sink_input_info &info) {
	const auto i = ranges::find(_inputs, info.index, &Input::index);
	const auto playing = (info.sink == _sink)
		&& !info.corked
		&& !info.mute
		&& Audible(info.volume);
	if (!playing) {
		if (i != end(_inputs)) {
			untrack(i);
		}
		return;
	} else if (i != end(_inputs)) {
		return;
	}
	const auto owner = ProcessOwner(info.proplist);
	if (owner == Owner::Unknown && info.client != PA_INVALID_INDEX) {
		_inputs.push_back({ .index = info.index, .client = info.client });
		Send(pa_context_get_client_info(
			_context,
			info.client,
			ClientInfo,
			this), "Querying a client");
	} else if (owner == Owner::Foreign) {
		if (const auto stream = record(info.index)) {
			_inputs.push_back({ .index = info.index, .stream = stream });
		}
	}
}

void AudioDeviceLoopbackLinux::Capture::clientReceived(
		const pa_client_info &info) {
	const auto foreign = (ProcessOwner(info.proplist) == Owner::Foreign);
	for (auto i = begin(_inputs); i != end(_inputs);) {
		if (!i->stream && i->client == info.index) {
			i->stream = foreign ? record(i->index) : nullptr;
			if (!i->stream) {
				i = _inputs.erase(i);
				continue;
			}
		}
		++i;
	}
}

void AudioDeviceLoopbackLinux::Capture::streamStateChanged(
		pa_stream *stream) {
	const auto i = ranges::find(_inputs, stream, &Input::stream);
	if (i == end(_inputs)) {
		return;
	}
	switch (pa_stream_get_state(stream)) {
	case PA_STREAM_READY: {
		const auto name = pa_stream_get_device_name(stream);
		if (name && _monitor == name) {
			i->ready = true;
		} else {
			LogFailed("Recording the sink monitor");
			untrack(i);
		}
	} break;
	case PA_STREAM_FAILED:
	case PA_STREAM_TERMINATED:
		untrack(i);
		break;
	}
}

void AudioDeviceLoopbackLinux::Capture::streamReadable(pa_stream *stream) {
	const auto i = ranges::find(_inputs, stream, &Input::stream);
	const auto input = (i != end(_inputs) && i->ready) ? &*i : nullptr;
	auto data = (const void*)nullptr;
	auto bytes = size_t();
	while (!pa_stream_peek(stream, &data, &bytes) && bytes > 0) {
		if (input) {
			Push(*input, data, bytes);
		}
		if (pa_stream_drop(stream) < 0) {
			break;
		}
	}
	if (input) {
		deliver();
	}
}

pa_stream *AudioDeviceLoopbackLinux::Capture::record(uint32_t input) {
	const auto spec = pa_sample_spec{
		.format = PA_SAMPLE_S16NE,
		.rate = kFrequency,
		.channels = kChannels,
	};
	const auto stream = pa_stream_new(
		_context,
		"Screen Sound",
		&spec,
		nullptr);
	if (!stream) {
		LogFailed("Creating a stream");
		return nullptr;
	} else if (input != PA_INVALID_INDEX
		&& pa_stream_set_monitor_stream(stream, input) < 0) {
		// Without the selector the stream would record the whole sink.
		LogFailed("Selecting a sink input");
		pa_stream_unref(stream);
		return nullptr;
	}
	pa_stream_set_state_callback(stream, StreamState, this);
	pa_stream_set_read_callback(stream, StreamRead, this);
	const auto attributes = pa_buffer_attr{
		.maxlength = uint32_t(-1),
		.tlength = uint32_t(-1),
		.prebuf = uint32_t(-1),
		.minreq = uint32_t(-1),
		.fragsize = uint32_t(kPartFrames * kFrameBytes),
	};
	const auto flags = pa_stream_flags_t(PA_STREAM_DONT_MOVE
		| PA_STREAM_ADJUST_LATENCY);
	if (pa_stream_connect_record(
			stream,
			_monitor.c_str(),
			&attributes,
			flags) < 0) {
		LogFailed("Connecting a stream");
		ReleaseStream(stream);
		return nullptr;
	}
	return stream;
}

void AudioDeviceLoopbackLinux::Capture::untrack(Inputs::iterator i) {
	ReleaseStream(i->stream);
	_inputs.erase(i);
}

void AudioDeviceLoopbackLinux::Capture::deliver() {
	while (true) {
		auto shortest = kQueueSamples;
		auto longest = 0;
		for (const auto &input : _inputs) {
			if (input.ready) {
				shortest = std::min(shortest, int(input.queue.size()));
				longest = std::max(longest, int(input.queue.size()));
			}
		}
		if (longest < kPartSamples
			|| (shortest < kPartSamples && longest <= kQueueSamples)) {
			return;
		}
		_mix.fill(0);
		for (auto &input : _inputs) {
			if (!input.ready || int(input.queue.size()) < kPartSamples) {
				continue;
			}
			const auto from = begin(input.queue);
			for (auto i = 0; i != kPartSamples; ++i) {
				_mix[i] += from[i];
			}
			input.queue.erase(from, from + kPartSamples);
		}
		for (auto i = 0; i != kPartSamples; ++i) {
			_part[i] = int16_t(std::clamp(_mix[i], -32768, 32767));
		}
		_buffer->SetRecordedBuffer(_part.data(), kPartFrames);
		_buffer->DeliverRecordedData();
	}
}

AudioDeviceLoopbackLinux::AudioDeviceLoopbackLinux(
		webrtc::TaskQueueFactory *taskQueueFactory)
: _audioDeviceBuffer(webrtc::CreateEnvironment(taskQueueFactory)) {
}

AudioDeviceLoopbackLinux::~AudioDeviceLoopbackLinux() {
	Terminate();
}

int32_t AudioDeviceLoopbackLinux::ActiveAudioLayer(
		AudioLayer *audioLayer) const {
	*audioLayer = kPlatformDefaultAudio;
	return 0;
}

int32_t AudioDeviceLoopbackLinux::RegisterAudioCallback(
		webrtc::AudioTransport *audioCallback) {
	return _audioDeviceBuffer.RegisterAudioCallback(audioCallback);
}

int32_t AudioDeviceLoopbackLinux::Init() {
	_initialized = true;
	return 0;
}

int32_t AudioDeviceLoopbackLinux::Terminate() {
	StopRecording();
	_initialized = false;
	return 0;
}

bool AudioDeviceLoopbackLinux::Initialized() const {
	return _initialized;
}

int16_t AudioDeviceLoopbackLinux::RecordingDevices() {
	return 1;
}

int32_t AudioDeviceLoopbackLinux::PlayoutDeviceName(
		uint16_t index,
		char name[webrtc::kAdmMaxDeviceNameSize],
		char guid[webrtc::kAdmMaxGuidSize]) {
	return -1;
}

int32_t AudioDeviceLoopbackLinux::RecordingDeviceName(
		uint16_t index,
		char name[webrtc::kAdmMaxDeviceNameSize],
		char guid[webrtc::kAdmMaxGuidSize]) {
	if (index != 0) {
		return -1;
	}
	constexpr char kName[] = "System Audio";
	constexpr char kGuid[] = "linux_pulse_loopback_device_id";
	std::memcpy(name, kName, sizeof(kName));
	std::memcpy(guid, kGuid, sizeof(kGuid));
	return 0;
}

int32_t AudioDeviceLoopbackLinux::SetPlayoutDevice(uint16_t index) {
	return -1;
}

int32_t AudioDeviceLoopbackLinux::SetPlayoutDevice(
		WindowsDeviceType device) {
	return -1;
}

int32_t AudioDeviceLoopbackLinux::SetRecordingDevice(uint16_t index) {
	return (index == 0) ? 0 : -1;
}

int32_t AudioDeviceLoopbackLinux::SetRecordingDevice(
		WindowsDeviceType device) {
	return 0;
}

int32_t AudioDeviceLoopbackLinux::PlayoutIsAvailable(bool *available) {
	*available = false;
	return 0;
}

int32_t AudioDeviceLoopbackLinux::InitPlayout() {
	return -1;
}

bool AudioDeviceLoopbackLinux::PlayoutIsInitialized() const {
	return false;
}

int32_t AudioDeviceLoopbackLinux::RecordingIsAvailable(bool *available) {
	*available = true;
	return 0;
}

int32_t AudioDeviceLoopbackLinux::InitRecording() {
	if (!_initialized) {
		return -1;
	} else if (_recordingInitialized) {
		return 0;
	}
	_recordingInitialized = true;
	_audioDeviceBuffer.SetRecordingSampleRate(kFrequency);
	_audioDeviceBuffer.SetRecordingChannels(kChannels);
	return 0;
}

bool AudioDeviceLoopbackLinux::RecordingIsInitialized() const {
	return _recordingInitialized;
}

int32_t AudioDeviceLoopbackLinux::StartPlayout() {
	return -1;
}

int32_t AudioDeviceLoopbackLinux::StartRecording() {
	if (!_recordingInitialized) {
		return -1;
	} else if (_recording) {
		return 0;
	}
	_recording = true;
	_audioDeviceBuffer.StartRecording();
	_capture = std::make_unique<Capture>(&_audioDeviceBuffer);
	return 0;
}

int32_t AudioDeviceLoopbackLinux::StopRecording() {
	if (_recording) {
		_recording = false;
		_capture = nullptr;
		_audioDeviceBuffer.StopRecording();
	}
	_recordingInitialized = false;
	return 0;
}

bool AudioDeviceLoopbackLinux::Recording() const {
	return _recording;
}

int32_t AudioDeviceLoopbackLinux::InitSpeaker() {
	return -1;
}

bool AudioDeviceLoopbackLinux::SpeakerIsInitialized() const {
	return false;
}

int32_t AudioDeviceLoopbackLinux::SpeakerVolumeIsAvailable(bool *available) {
	*available = false;
	return 0;
}

int32_t AudioDeviceLoopbackLinux::SetSpeakerVolume(uint32_t volume) {
	return -1;
}

int32_t AudioDeviceLoopbackLinux::SpeakerVolume(uint32_t *volume) const {
	return -1;
}

int32_t AudioDeviceLoopbackLinux::MaxSpeakerVolume(
		uint32_t *maxVolume) const {
	return -1;
}

int32_t AudioDeviceLoopbackLinux::MinSpeakerVolume(
		uint32_t *minVolume) const {
	return -1;
}

int32_t AudioDeviceLoopbackLinux::MicrophoneVolumeIsAvailable(
		bool *available) {
	*available = false;
	return 0;
}

int32_t AudioDeviceLoopbackLinux::SetMicrophoneVolume(uint32_t volume) {
	return -1;
}

int32_t AudioDeviceLoopbackLinux::MicrophoneVolume(uint32_t *volume) const {
	return -1;
}

int32_t AudioDeviceLoopbackLinux::MaxMicrophoneVolume(
		uint32_t *maxVolume) const {
	return -1;
}

int32_t AudioDeviceLoopbackLinux::MinMicrophoneVolume(
		uint32_t *minVolume) const {
	return -1;
}

int32_t AudioDeviceLoopbackLinux::SpeakerMuteIsAvailable(bool *available) {
	*available = false;
	return 0;
}

int32_t AudioDeviceLoopbackLinux::SetSpeakerMute(bool enable) {
	return -1;
}

int32_t AudioDeviceLoopbackLinux::SpeakerMute(bool *enabled) const {
	return -1;
}

int32_t AudioDeviceLoopbackLinux::MicrophoneMuteIsAvailable(
		bool *available) {
	*available = false;
	return 0;
}

int32_t AudioDeviceLoopbackLinux::SetMicrophoneMute(bool enable) {
	return -1;
}

int32_t AudioDeviceLoopbackLinux::MicrophoneMute(bool *enabled) const {
	return -1;
}

int32_t AudioDeviceLoopbackLinux::SetStereoPlayout(bool enable) {
	return -1;
}

int32_t AudioDeviceLoopbackLinux::StereoPlayout(bool *enabled) const {
	return -1;
}

int32_t AudioDeviceLoopbackLinux::StereoRecordingIsAvailable(
		bool *available) const {
	*available = true;
	return 0;
}

int32_t AudioDeviceLoopbackLinux::SetStereoRecording(bool enable) {
	return enable ? 0 : -1;
}

int32_t AudioDeviceLoopbackLinux::StereoRecording(bool *enabled) const {
	*enabled = true;
	return 0;
}

bool AudioDeviceLoopbackLinux::IsSupported() {
	auto lock = QMutexLocker(OpenALDeviceListMutex());
	const auto devices = alcGetString(nullptr, ALC_CAPTURE_DEVICE_SPECIFIER);
	if (!devices) {
		return false;
	}
	for (auto i = devices; *i != 0; i += std::strlen(i) + 1) {
		if (LooksLikeLoopbackDevice(i)) {
			return true;
		}
	}
	return false;
}

} // namespace Webrtc::details
