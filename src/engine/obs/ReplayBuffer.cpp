#include "ReplayBuffer.h"

#include "Recorder.h" // makeEncoders
#include "Redact.h"
#include "Remux.h" // playableSeconds
#include "Streamer.h"
#include "Utf8.h"

#include <obs.h>
#include <util/bmem.h>
#include <util/platform.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <thread>
#include <utility>

namespace getup::obs {

namespace {
constexpr int kIdle = 0, kStarting = 1, kBuffering = 2, kStopping = 3, kFinished = 4;
constexpr int kNoSave = 0, kAsked = 1, kWriting = 2, kChecking = 3, kSaved = 4;
constexpr int kKeyframeSec = 2;         // makeEncoders
constexpr int64_t kMuxGraceMs = 2000;   // between the muxer's end and its "saved" signal

int64_t nowMs()
{
	return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

std::string expandName(const std::string &format)
{
	char *raw = os_generate_formatted_filename("", true, format.c_str());
	const std::string name = raw ? raw : "";
	bfree(raw);
	return name;
}
} // namespace

int replayMemoryMb(int seconds, int videoKbps, int audioKbps)
{
	// libobs never drops the last three keyframe groups. A quarter more covers container timing and bitrate overshoot.
	const double held = (std::max)(seconds, 3 * kKeyframeSec);
	return int(std::ceil((double(videoKbps) + audioKbps) * 1000 / 8 * held * 1.25 / 1048576)) + 16;
}

ReplayBuffer::ReplayBuffer(ObsRuntime &runtime) : rt_(runtime), shared_(std::make_unique<Shared>()) {}
ReplayBuffer::~ReplayBuffer() { close(); }

void ReplayBuffer::onStart(void *p, calldata_t *)
{
	auto *s = static_cast<Shared *>(p);
	s->startMs = nowMs();
	int expect = kStarting;
	s->phase.compare_exchange_strong(expect, kBuffering);
}
void ReplayBuffer::onStop(void *p, calldata_t *cd)
{
	auto *s = static_cast<Shared *>(p);
	s->stopCode = static_cast<int>(calldata_int(cd, "code"));
	s->phase = kFinished;
}
void ReplayBuffer::onSaving(void *p, calldata_t *)
{
	int expect = kAsked;
	static_cast<Shared *>(p)->save.compare_exchange_strong(expect, kWriting);
}
// On the muxer thread, after the file is closed. libobs sends this even when the muxer process failed to finish the file, so the
// file itself decides.
void ReplayBuffer::onSaved(void *p, calldata_t *)
{
	auto *s = static_cast<Shared *>(p);
	int expect = kWriting;
	if (!s->save.compare_exchange_strong(expect, kChecking))
		return;
	s->clipSeconds = playableSeconds(s->target);
	s->save = kSaved;
}

void ReplayBuffer::close()
{
	if (!output_)
		return;
	stop();
	const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
	while (info(), output_ && std::chrono::steady_clock::now() < deadline)
		std::this_thread::sleep_for(std::chrono::milliseconds(20));
	if (output_) {
		obs_output_force_stop(output_.get());
		reap();
	}
}

Status ReplayBuffer::err(const char *code, std::string msg) const { return Status{Error{code, getup::redactSecrets(msg), {}}}; }

void ReplayBuffer::reap()
{
	if (!output_)
		return;
	if (signal_handler_t *sh = obs_output_get_signal_handler(output_.get())) {
		signal_handler_disconnect(sh, "start", onStart, shared_.get());
		signal_handler_disconnect(sh, "stop", onStop, shared_.get());
		signal_handler_disconnect(sh, "saving", onSaving, shared_.get());
		signal_handler_disconnect(sh, "saved", onSaved, shared_.get());
	}
	output_.reset();
	venc_.reset();
	aenc_.reset();
	shared_->phase = kIdle;
	shared_->save = kNoSave;
}

// libobs answers with a path only while no file is being written.
bool ReplayBuffer::muxing() const
{
	calldata_t cd = {};
	const char *path = nullptr;
	const bool busy = proc_handler_call(obs_output_get_proc_handler(output_.get()), "get_last_replay", &cd) && !calldata_get_string(&cd, "path", &path);
	calldata_free(&cd);
	return busy;
}

void ReplayBuffer::collectSave()
{
	auto failed = [&](std::string why) {
		++last_.failed;
		last_.saveError = getup::redactSecrets(why);
	};
	const int64_t endedMs = std::exchange(muxEndedMs_, 0);
	int now = shared_->save.load();
	if (now == kSaved) {
		if (shared_->clipSeconds) {
			++last_.saved;
			last_.lastSaved = shared_->target;
			last_.lastSeconds = *shared_->clipSeconds;
		} else {
			failed("The replay file is damaged and was not added to your replays: " + toUtf8(shared_->target.filename()));
		}
		shared_->save = kNoSave;
	} else if (now == kWriting && !muxing()) { // a muxer that fails sends no "saved" signal and usually ends the whole output
		muxEndedMs_ = endedMs ? endedMs : nowMs();
		if (nowMs() - muxEndedMs_ > kMuxGraceMs && shared_->save.compare_exchange_strong(now, kNoSave)) {
			const bool ended = shared_->phase.load() == kFinished;
			failed(std::string("The replay could not be written") + (ended ? " and the replay buffer stopped" : "") + ". Check the free space and the recording folder" +
			       (ended ? ", then start it again." : "."));
			if (ended)
				last_.lastError = last_.saveError;
		}
	} else if (now == kAsked && shared_->phase.load() == kFinished && shared_->save.compare_exchange_strong(now, kNoSave)) {
		failed("The replay was not saved because the replay buffer ended first.");
	}
}

Status ReplayBuffer::start(const ReplayConfig &asked)
{
	ReplayConfig cfg = asked;
	namespace fs = std::filesystem;
	if (!rt_.onOwnerThread())
		return err("wrong_thread", "Engine calls must run on the thread that created the runtime.");
	info();
	if (output_)
		return err("already_buffering", "The replay buffer is already running.");
	last_ = {};
	stopWanted_ = false;

	std::error_code ec;
	if (!fs::is_directory(cfg.directory, ec))
		return err("invalid_output_path", "The replay folder does not exist. Choose an existing folder.");
	const ContainerSpec *container = findContainer(cfg.container);
	if (!container)
		return err("config_invalid", "Unknown recording format.");
	if (cfg.seconds < 1 || cfg.seconds > 1200)
		return err("config_invalid", "Replay length must be 1-1200 s.");
	if (cfg.sameAsStream) {
		const StreamProfileCheck p = checkStreamProfile(*cfg.sameAsStream);
		if (!p.error.empty())
			return err("encoder_incompatible", p.error);
		cfg.videoBitrateKbps = p.videoKbps;
		cfg.audioBitrateKbps = p.audioKbps;
	}
	if (cfg.videoBitrateKbps < 100 || cfg.videoBitrateKbps > 100000 || cfg.audioBitrateKbps < 32 || cfg.audioBitrateKbps > 1024)
		return err("config_invalid", "Video bitrate must be 100-100000 kbps and audio bitrate 32-1024 kbps.");
	if (cfg.filenameFormat.empty() || cfg.filenameFormat.find_first_of("/\\:") != std::string::npos)
		return err("config_invalid", "The file name format must not contain / \\ or : and must not be empty.");
	if (expandName(cfg.filenameFormat).size() > 200) // libobs cuts names at 255 bytes, extension included
		return err("config_invalid", "The file name format is too long.");
	memoryMb_ = replayMemoryMb(cfg.seconds, cfg.videoBitrateKbps, cfg.audioBitrateKbps);
	if (const uint64_t freeMb = os_get_sys_free_size() / 1048576; freeMb && uint64_t(memoryMb_) > freeMb / 2)
		return err("memory", "This replay length and bitrate need up to " + std::to_string(memoryMb_) + " MB of memory and " + std::to_string(freeMb) +
					     " MB are free. Shorten the replay or lower the bitrate.");
	if (obs_source_t *prog = obs_get_output_source(0))
		obs_source_release(prog);
	else
		return err("no_program", "There is no scene on air to buffer.");

	if (Status st = cfg.sameAsStream ? makeStreamEncoders(*cfg.sameAsStream, venc_, aenc_)
					 : makeEncoders(cfg.videoEncoderId, cfg.audioEncoderId, cfg.videoBitrateKbps, cfg.audioBitrateKbps, "getup replay", nullptr, venc_, aenc_, 0, cfg.canvas);
	    !st.ok())
		return st;

	DataRef os(obs_data_create());
	obs_data_set_string(os.get(), "directory", toUtf8(cfg.directory).c_str());
	obs_data_set_string(os.get(), "extension", container->extension);
	if (*container->muxerSettings)
		obs_data_set_string(os.get(), "muxer_settings", container->muxerSettings);
	obs_data_set_bool(os.get(), "allow_spaces", true);
	obs_data_set_int(os.get(), "max_time_sec", cfg.seconds);
	obs_data_set_int(os.get(), "max_size_mb", memoryMb_);
	output_.reset(obs_output_create("replay_buffer", "getup replay", os.get(), nullptr));
	if (!output_) {
		venc_.reset();
		aenc_.reset();
		return err("output_unsupported", "The replay buffer output is not available.");
	}
	obs_output_set_video_encoder(output_.get(), venc_.get());
	obs_output_set_audio_encoder(output_.get(), aenc_.get(), 0);

	cfg_ = cfg;
	shared_->phase = kStarting;
	shared_->stopCode = 0;
	shared_->startMs = 0;
	signal_handler_t *sh = obs_output_get_signal_handler(output_.get());
	signal_handler_connect(sh, "start", onStart, shared_.get());
	signal_handler_connect(sh, "stop", onStop, shared_.get());
	signal_handler_connect(sh, "saving", onSaving, shared_.get());
	signal_handler_connect(sh, "saved", onSaved, shared_.get());
	if (!obs_output_start(output_.get())) {
		const char *le = obs_output_get_last_error(output_.get());
		std::string why = le && *le ? le : "The replay buffer failed to start.";
		reap();
		last_.lastError = getup::redactSecrets(why);
		return err("output_start_failed", why);
	}
	return {};
}

Status ReplayBuffer::save()
{
	namespace fs = std::filesystem;
	if (!rt_.onOwnerThread())
		return err("wrong_thread", "Engine calls must run on the thread that created the runtime.");
	info();
	if (!output_ || stopWanted_ || shared_->phase.load() != kBuffering)
		return err("not_buffering", "The replay buffer is not running.");
	if (shared_->save.load() != kNoSave)
		return err("save_in_progress", "A replay is still being saved.");
	std::error_code ec;
	if (const auto space = fs::space(cfg_.directory, ec); !ec && space.available / 1048576 < uint64_t(memoryMb_))
		return err("disk_space", "Not enough free space for the replay: up to " + std::to_string(memoryMb_) + " MB are needed. Free some and save again; the buffer keeps running.");

	// libobs would replace a file of the same name (a format without seconds, or two saves in one second): hand it a free one.
	const std::string base = expandName(cfg_.filenameFormat), ext = std::string(".") + findContainer(cfg_.container)->extension;
	std::string name = base;
	for (int n = 1; fs::exists(cfg_.directory / fromUtf8(name + ext), ec); ++n)
		name = base + " (" + std::to_string(n) + ")";
	shared_->target = cfg_.directory / fromUtf8(name + ext);
	for (size_t i = 0; (i = name.find('%', i)) != std::string::npos; i += 2)
		name.insert(i, 1, '%'); // already expanded: keep libobs from expanding it again
	DataRef os(obs_data_create());
	obs_data_set_string(os.get(), "format", name.c_str());
	obs_output_update(output_.get(), os.get());

	shared_->save = kAsked; // libobs starts writing on the next data packet
	calldata_t cd = {};
	const bool ok = proc_handler_call(obs_output_get_proc_handler(output_.get()), "save", &cd);
	calldata_free(&cd);
	if (!ok) {
		shared_->save = kNoSave;
		return err("save_failed", "libobs refused to save the replay.");
	}
	return {};
}

Status ReplayBuffer::stop()
{
	if (!rt_.onOwnerThread())
		return err("wrong_thread", "Engine calls must run on the thread that created the runtime.");
	if (!output_)
		return err("not_buffering", "The replay buffer is not running.");
	stopWanted_ = true;
	info();
	return {};
}

ReplayInfo ReplayBuffer::info()
{
	if (output_) {
		collectSave();
		if (shared_->save.load() == kNoSave) { // a save in progress still needs the output
			for (int from : {kStarting, kBuffering})
				if (int expect = from; stopWanted_ && shared_->phase.compare_exchange_strong(expect, kStopping))
					obs_output_stop(output_.get());
			if (shared_->phase.load() == kFinished) {
				if (shared_->stopCode.load() != OBS_OUTPUT_SUCCESS && last_.lastError.empty()) {
					const char *le = obs_output_get_last_error(output_.get());
					last_.lastError = getup::redactSecrets(le && *le ? le : "The replay buffer stopped with an error.");
				}
				reap();
			}
		}
	}
	ReplayInfo r = last_;
	if (output_) {
		const int phase = shared_->phase.load();
		r.state = stopWanted_ || phase >= kStopping ? ReplayState::Stopping : phase == kStarting ? ReplayState::Starting : ReplayState::Buffering;
		if (r.state == ReplayState::Buffering)
			r.buffered = (std::min)(double(cfg_.seconds), (nowMs() - shared_->startMs.load()) / 1000.0);
		r.saving = shared_->save.load() != kNoSave;
	}
	return r;
}

} // namespace getup::obs
