#include "Recorder.h"
#include "Streamer.h"

#include "Redact.h"
#include "Utf8.h"

#include <obs.h>
#include <util/bmem.h>
#include <util/platform.h>

#include <algorithm>
#include <chrono>
#include <thread>

namespace getup::obs {

namespace {

constexpr int kIdle = 0, kStarting = 1, kRecording = 2, kStopping = 3, kFinished = 4;
constexpr int64_t kMinPauseMs = 100; // several audio blocks (~21 ms each)
constexpr uint64_t kMinFreeBytes = 512ull * 1024 * 1024; // OBS warns below this too

int64_t nowMs()
{
	return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

std::string describeStop(int code)
{
	switch (code) {
	case OBS_OUTPUT_NO_SPACE: return "The disk is full.";
	case OBS_OUTPUT_BAD_PATH: return "The recording path is not valid or not writable.";
	case OBS_OUTPUT_UNSUPPORTED: return "The selected encoder or container is not supported on this computer.";
	case OBS_OUTPUT_ENCODE_ERROR: return "The encoder failed while recording.";
	default: return "The recording stopped with an error.";
	}
}

// The encoder that another stream already uses with exactly this name, type and settings, for this picture (null: sound), or null. libobs is the pool: it lists the
// encoders, counts their references and destroys each one with its last user.
EncoderRef findEncoder(const std::string &name, const std::string &id, obs_data_t *settings, const video_t *picture)
{
	struct Search {
		const std::string &name, &id;
		std::string settings;
		const video_t *picture;
		obs_encoder_t *found = nullptr;
	} search{name, id, obs_data_get_json(settings), picture};
	obs_enum_encoders([](void *p, obs_encoder_t *e) {
		auto &s = *static_cast<Search *>(p);
		DataRef theirs(obs_encoder_get_settings(e));
		if (s.name == obs_encoder_get_name(e) && s.id == obs_encoder_get_id(e) && s.settings == obs_data_get_json(theirs.get()) &&
		    (!s.picture || s.picture == obs_encoder_video(e)))
			s.found = obs_encoder_get_ref(e);
		return !s.found;
	}, &search);
	return EncoderRef(search.found);
}

} // namespace

const std::vector<ContainerSpec> &containers()
{
	static const std::vector<ContainerSpec> list = {
		{"mkv", "MKV (safest)", "mkv", "", true},
		{"mp4", "MP4", "mp4", "", true},
		{"fmp4", "Fragmented MP4 (crash-safe)", "mp4", "movflags=frag_keyframe+empty_moov+delay_moov", true},
		{"mov", "MOV", "mov", "", true},
		{"ts", "MPEG-TS", "ts", "", true},
		{"flv", "FLV (one audio track)", "flv", "", false},
	};
	return list;
}

const ContainerSpec *findContainer(const std::string &key)
{
	for (const ContainerSpec &c : containers())
		if (key == c.key)
			return &c;
	return nullptr;
}

std::vector<EncoderOption> listEncoders(bool video)
{
	std::vector<EncoderOption> out;
	const char *id = nullptr;
	for (size_t i = 0; obs_enum_encoder_types(i, &id); ++i) {
		if ((obs_get_encoder_type(id) == OBS_ENCODER_VIDEO) != video)
			continue;
		if (obs_get_encoder_caps(id) & (OBS_ENCODER_CAP_DEPRECATED | OBS_ENCODER_CAP_INTERNAL))
			continue;
		const char *name = obs_encoder_get_display_name(id);
		out.push_back({id, name && *name ? name : id});
	}
	return out;
}

EncoderSettings encoderSettings(const std::string &videoId, const std::string &audioId, int videoKbps, int audioKbps, obs_service_t *service)
{
	EncoderSettings s{DataRef(obs_encoder_defaults(videoId.c_str())), DataRef(obs_encoder_defaults(audioId.c_str()))};
	if (!s.video)
		s.video.reset(obs_data_create());
	obs_data_set_string(s.video.get(), "rate_control", "CBR");
	obs_data_set_int(s.video.get(), "bitrate", videoKbps);
	obs_data_set_int(s.video.get(), "keyint_sec", 2);
	if (!s.audio)
		s.audio.reset(obs_data_create());
	obs_data_set_int(s.audio.get(), "bitrate", audioKbps);
	if (service) {
		obs_service_apply_encoder_settings(service, s.video.get(), s.audio.get());
		// Twitch asks x264 for keyframes at fixed times only. That suits every service, and without it Twitch could not share with the rest.
		if (!*obs_data_get_string(s.video.get(), "x264opts"))
			obs_data_set_string(s.video.get(), "x264opts", "scenecut=0");
	}
	return s;
}

Status makeEncoders(const std::string &videoId, const std::string &audioId, int videoKbps, int audioKbps, const char *name,
		    obs_service_t *service, EncoderRef &video, EncoderRef &audio, size_t audioMixer, obs_canvas_t *canvas)
{
	auto bad = [](const char *code, std::string msg) { return Status{Error{code, std::move(msg), {}}}; };
	if (obs_get_encoder_type(videoId.c_str()) != OBS_ENCODER_VIDEO || !obs_get_encoder_codec(videoId.c_str()))
		return bad("encoder_unsupported", "Video encoder '" + videoId + "' is not available.");
	if (obs_get_encoder_type(audioId.c_str()) != OBS_ENCODER_AUDIO || !obs_get_encoder_codec(audioId.c_str()))
		return bad("encoder_unsupported", "Audio encoder '" + audioId + "' is not available.");
	const auto [vs, as] = encoderSettings(videoId, audioId, videoKbps, audioKbps, service);
	const std::string vname = std::string(name) + " video", aname = std::string(name) + " audio " + std::to_string(audioMixer + 1);
	video_t *const picture = canvas ? obs_canvas_get_video(canvas) : obs_get_video();
	if (service) {
		video = findEncoder(vname, videoId, vs.get(), picture);
		audio = findEncoder(aname, audioId, as.get(), nullptr);
	}
	const bool newVideo = !video, newAudio = !audio;
	if (newVideo)
		video.reset(obs_video_encoder_create(videoId.c_str(), vname.c_str(), vs.get(), nullptr));
	if (newAudio)
		audio.reset(obs_audio_encoder_create(audioId.c_str(), aname.c_str(), as.get(), audioMixer, nullptr));
	if (!video || !audio) {
		video.reset();
		audio.reset();
		return bad("encoder_failed", "Could not create the encoders.");
	}
	if (newVideo)
		obs_encoder_set_video(video.get(), picture);
	if (newAudio)
		obs_encoder_set_audio(audio.get(), obs_get_audio());
	return {};
}

Recorder::Recorder(ObsRuntime &runtime) : rt_(runtime), shared_(std::make_unique<Shared>()) {}

void Recorder::onStart(void *p, calldata_t *)
{
	static_cast<Shared *>(p)->startMs = nowMs();
	int expect = kStarting; // a stop that already won the race must not be overwritten
	static_cast<Shared *>(p)->phase.compare_exchange_strong(expect, kRecording);
}

void Recorder::onStop(void *p, calldata_t *cd)
{
	auto *s = static_cast<Shared *>(p);
	s->stopCode = static_cast<int>(calldata_int(cd, "code"));
	s->stopMs = nowMs();
	s->phase = kFinished;
}

Recorder::~Recorder()
{
	if (output_) {
		int p = shared_->phase.load();
		if (p == kStarting || p == kRecording) {
			shared_->phase = kStopping;
			obs_output_stop(output_.get());
		}
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
		while (shared_->phase.load() != kFinished && std::chrono::steady_clock::now() < deadline)
			std::this_thread::sleep_for(std::chrono::milliseconds(20));
		if (shared_->phase.load() != kFinished)
			obs_output_force_stop(output_.get());
		reap();
	}
}

Status Recorder::err(const char *code, std::string msg) const
{
	return Status{Error{code, getup::redactSecrets(msg), {}}};
}

void Recorder::reap()
{
	if (!output_)
		return;
	if (signal_handler_t *sh = obs_output_get_signal_handler(output_.get())) {
		signal_handler_disconnect(sh, "start", onStart, shared_.get());
		signal_handler_disconnect(sh, "stop", onStop, shared_.get());
	}
	output_.reset(); // output first: it references the encoders
	venc_.reset();
	aenc_.reset();
	extraAudio_.clear();
	shared_->phase = kIdle;
}

Status Recorder::start(const RecorderConfig &cfg)
{
	const Status s = open(cfg);
	return s.ok() ? begin() : s;
}

Status Recorder::startBoth(Recorder &a, const RecorderConfig &forA, Recorder &b, const RecorderConfig &forB)
{
	Status s = a.open(forA);
	if (!s.ok())
		return s;
	const auto drop = [](Recorder &r) { r.reap(), r.last_ = {}; }; // it has written nothing
	if (s = b.open(forB); !s.ok()) {
		drop(a);
		return s;
	}
	if (s = a.begin(); !s.ok()) {
		drop(b);
		return s;
	}
	if (s = b.begin(); !s.ok())
		(void)a.stop();
	return s;
}

Status Recorder::startFailed()
{
	const char *le = obs_output_get_last_error(output_.get());
	const std::string why = le && *le ? le : "The output failed to start.";
	reap();
	last_ = {};
	last_.lastError = getup::redactSecrets(why);
	return err("output_start_failed", why);
}

Status Recorder::open(const RecorderConfig &cfg)
{
	namespace fs = std::filesystem;
	if (!rt_.onOwnerThread())
		return err("wrong_thread", "Engine calls must run on the thread that created the runtime.");
	info(); // reaps a finished session so the state below is current
	if (output_)
		return err("already_recording", "A recording is already in progress.");
	last_ = {};

	std::error_code ec;
	if (!fs::is_directory(cfg.directory, ec))
		return err("invalid_output_path", "The recording folder does not exist. Choose an existing folder.");
	if (fs::space(cfg.directory, ec).available < kMinFreeBytes && !ec)
		return err("disk_space", "Less than 512 MB is free in the recording folder.");
	const ContainerSpec *container = findContainer(cfg.container);
	if (!container)
		return err("config_invalid", "Unknown recording format.");
	if (cfg.tracks < 1 || cfg.tracks > 63)
		return err("config_invalid", "Choose at least one audio track (1-6).");
	if (!container->multiTrack && (cfg.tracks & (cfg.tracks - 1)) != 0)
		return err("config_invalid", std::string(container->label) + " can carry only one audio track.");
	if (cfg.videoBitrateKbps < 100 || cfg.videoBitrateKbps > 100000 || cfg.audioBitrateKbps < 32 || cfg.audioBitrateKbps > 1024)
		return err("config_invalid", "Video bitrate must be 100-100000 kbps and audio bitrate 32-1024 kbps.");
	if (obs_source_t *prog = obs_get_output_source(0))
		obs_source_release(prog);
	else
		return err("no_program", "There is no scene on air to record.");

	// File name from OBS's own token expander; it must stay inside the folder (no separators or drive letters).
	char *raw = os_generate_formatted_filename(container->extension, !cfg.spaceFreeNames, cfg.filenameFormat.c_str());
	const std::string name = raw ? raw : "";
	bfree(raw);
	if (name.empty() || name.find_first_of("/\\:") != std::string::npos)
		return err("config_invalid", "The file name format must not contain / \\ or : and must not be empty.");
	fs::path path = cfg.directory / fromUtf8(name);
	const std::wstring stem = path.stem().wstring(), ext = path.extension().wstring();
	for (int n = 1; fs::exists(path, ec); ++n) // never overwrite
		path = cfg.directory / (stem + L" (" + std::to_wstring(n) + L")" + ext);

	// One audio encoder per selected track, each reading its own mixer (libobs mixes a source into the tracks its strip chose).
	std::vector<size_t> trackIdx;
	for (size_t i = 0; i < 6; ++i)
		if (cfg.tracks & (1 << i))
			trackIdx.push_back(i);
	sharesStream_ = cfg.sameAsStream != nullptr;
	if (Status st = sharesStream_ ? makeStreamEncoders(*cfg.sameAsStream, venc_, aenc_, trackIdx[0])
				      : makeEncoders(cfg.videoEncoderId, cfg.audioEncoderId, cfg.videoBitrateKbps, cfg.audioBitrateKbps, "getup rec", nullptr, venc_, aenc_, trackIdx[0], cfg.canvas);
	    !st.ok())
		return st;
	const DataRef first(obs_encoder_get_settings(aenc_.get()));
	for (size_t k = 1; k < trackIdx.size(); ++k) {
		EncoderRef more;
		const std::string trackName = "getup rec audio " + std::to_string(trackIdx[k] + 1);
		DataRef as(obs_data_create());
		obs_data_apply(as.get(), first.get());
		more.reset(obs_audio_encoder_create(obs_encoder_get_id(aenc_.get()), trackName.c_str(), as.get(), trackIdx[k], nullptr));
		if (!more) {
			venc_.reset();
			aenc_.reset();
			extraAudio_.clear();
			return err("encoder_failed", "Could not create the encoder for audio track " + std::to_string(trackIdx[k] + 1) + ".");
		}
		obs_encoder_set_audio(more.get(), obs_get_audio());
		extraAudio_.push_back(std::move(more));
	}

	DataRef os(obs_data_create());
	obs_data_set_string(os.get(), "path", toUtf8(path).c_str());
	if (*container->muxerSettings)
		obs_data_set_string(os.get(), "muxer_settings", container->muxerSettings);
	output_.reset(obs_output_create("ffmpeg_muxer", "getup rec", os.get(), nullptr));
	if (!output_) {
		venc_.reset();
		aenc_.reset();
		extraAudio_.clear();
		return err("output_unsupported", "The ffmpeg_muxer output is not available.");
	}
	obs_output_set_video_encoder(output_.get(), venc_.get());
	obs_output_set_audio_encoder(output_.get(), aenc_.get(), 0);
	for (size_t k = 0; k < extraAudio_.size(); ++k)
		obs_output_set_audio_encoder(output_.get(), extraAudio_[k].get(), k + 1);

	pauseMs_ = pausedTotalMs_ = stopAskedMs_ = 0;
	lowSpaceBytes_ = cfg.lowSpaceBytes;
	stallStopMs_ = cfg.stallStopMs;
	last_.path = path;
	return obs_output_initialize_encoders(output_.get(), 0) ? Status{} : startFailed();
}

Status Recorder::begin()
{
	shared_->phase = kStarting;
	shared_->stopCode = 0;
	shared_->startMs = 0;
	shared_->stopMs = 0;
	signal_handler_t *sh = obs_output_get_signal_handler(output_.get());
	signal_handler_connect(sh, "start", onStart, shared_.get());
	signal_handler_connect(sh, "stop", onStop, shared_.get());
	return obs_output_start(output_.get()) ? Status{} : startFailed();
}

Status Recorder::stop()
{
	if (!rt_.onOwnerThread())
		return err("wrong_thread", "Engine calls must run on the thread that created the runtime.");
	if (!output_)
		return err("not_recording", "No recording is in progress.");
	for (int from : {kStarting, kRecording}) {
		int expect = from;
		if (shared_->phase.compare_exchange_strong(expect, kStopping)) {
			settlePause();
			stopAskedMs_ = nowMs();
			obs_output_stop(output_.get()); // libobs unpauses a paused output before stopping it
			return {};
		}
	}
	// Asked again while finalizing: force it only once it is clearly stuck, so a double click never damages the file.
	if (shared_->phase.load() == kStopping && nowMs() - stopAskedMs_ >= stallStopMs_)
		obs_output_force_stop(output_.get());
	return {}; // already stopping or finished: info() reports the end
}

Status Recorder::pause(bool on)
{
	if (!rt_.onOwnerThread())
		return err("wrong_thread", "Engine calls must run on the thread that created the runtime.");
	if (!output_ || shared_->phase.load() != kRecording)
		return err("not_recording", "No recording is in progress.");
	if (obs_output_paused(output_.get()) == on)
		return {};
	if (sharesStream_)
		return err("shared_encoder", "This recording uses the encoding of the stream, which would freeze with it, so it cannot be paused. For a recording that can, choose a quality of its own in Settings, Output, Recording.");
	if (!obs_output_can_pause(output_.get()))
		return err("output_unsupported", "This recording format cannot be paused.");
	if (!on)
		settlePause();
	if (!obs_output_pause(output_.get(), on)) // refused while the previous pause or resume is still being applied
		return err("pause_failed", on ? "The recording could not be paused. Try again." : "The recording could not be resumed. Try again.");
	if (on) {
		pauseMs_ = nowMs();
	} else {
		pausedTotalMs_ += nowMs() - pauseMs_;
		pauseMs_ = 0;
	}
	return {};
}

// libobs loses an unpause that lands in the same audio block as its pause: the encoder stays paused and the file never
// finalizes. Only a near-simultaneous double press ever waits here.
void Recorder::settlePause() const
{
	if (pauseMs_)
		std::this_thread::sleep_for(std::chrono::milliseconds((std::max<int64_t>)(0, pauseMs_ + kMinPauseMs - nowMs())));
}

double Recorder::elapsed() const
{
	const int64_t start = shared_->startMs.load();
	if (!start)
		return 0;
	const int64_t stop = shared_->stopMs.load();
	const int64_t end = pauseMs_ ? pauseMs_ : stop ? stop : nowMs(); // a stop from pause ends the media where it paused
	return (std::max<int64_t>)(0, end - start - pausedTotalMs_) / 1000.0;
}

RecorderInfo Recorder::info()
{
	if (output_ && shared_->phase.load() == kFinished) {
		last_.stopCode = shared_->stopCode.load();
		last_.frames = obs_output_get_total_frames(output_.get());
		last_.droppedFrames = obs_output_get_frames_dropped(output_.get());
		last_.bytes = obs_output_get_total_bytes(output_.get());
		last_.seconds = elapsed();
		if (last_.stopCode != OBS_OUTPUT_SUCCESS) {
			const char *le = obs_output_get_last_error(output_.get());
			last_.lastError = getup::redactSecrets(le && *le ? le : describeStop(last_.stopCode));
		}
		reap();
	}
	RecorderInfo r = last_;
	if (output_) {
		switch (shared_->phase.load()) {
		case kStarting: r.state = RecorderState::Starting; break;
		case kRecording: r.state = obs_output_paused(output_.get()) ? RecorderState::Paused : RecorderState::Recording; break;
		default: r.state = RecorderState::Stopping;
		}
		r.seconds = elapsed();
		r.canPause = !sharesStream_ && obs_output_can_pause(output_.get());
		std::error_code ec;
		const auto space = std::filesystem::space(last_.path.parent_path(), ec);
		if (!ec) {
			r.freeBytes = space.available;
			r.lowSpace = space.available < lowSpaceBytes_;
		}
		r.stalled = r.state == RecorderState::Stopping && stopAskedMs_ && nowMs() - stopAskedMs_ >= stallStopMs_;
		r.bytes = obs_output_get_total_bytes(output_.get());
		r.frames = obs_output_get_total_frames(output_.get());
		r.droppedFrames = obs_output_get_frames_dropped(output_.get());
	}
	return r;
}

} // namespace getup::obs
