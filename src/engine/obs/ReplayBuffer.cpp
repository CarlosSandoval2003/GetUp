#include "ReplayBuffer.h"

#include "Recorder.h" // makeEncoders
#include "Redact.h"

#include <obs.h>

#include <chrono>
#include <thread>

namespace getup::obs {

namespace {
constexpr int kIdle = 0, kStarting = 1, kBuffering = 2, kStopping = 3, kFinished = 4;
}

ReplayBuffer::ReplayBuffer(ObsRuntime &runtime) : rt_(runtime), shared_(std::make_unique<Shared>()) {}

void ReplayBuffer::onStart(void *p, calldata_t *)
{
	int expect = kStarting;
	static_cast<Shared *>(p)->phase.compare_exchange_strong(expect, kBuffering);
}
void ReplayBuffer::onStop(void *p, calldata_t *cd)
{
	auto *s = static_cast<Shared *>(p);
	s->stopCode = static_cast<int>(calldata_int(cd, "code"));
	s->phase = kFinished;
}
namespace {
int64_t nowSec() { return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
// shortcut: libobs sends no signal when a save fails inside the muxer, so "saving" is considered stale after this long.
constexpr int64_t kSaveStaleSec = 120;
} // namespace

void ReplayBuffer::onSaving(void *p, calldata_t *)
{
	auto *s = static_cast<Shared *>(p);
	s->savingSince = nowSec();
	s->saving = true;
}
void ReplayBuffer::onSaved(void *p, calldata_t *)
{
	auto *s = static_cast<Shared *>(p);
	++s->saved;
	s->saving = false;
}

ReplayBuffer::~ReplayBuffer()
{
	if (!output_)
		return;
	if (int p = shared_->phase.load(); p == kStarting || p == kBuffering) {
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
	last_.lastSaved = lastReplayPath(); // before the output goes
	output_.reset();
	venc_.reset();
	aenc_.reset();
	shared_->phase = kIdle;
}

std::filesystem::path ReplayBuffer::lastReplayPath() const
{
	if (!output_)
		return last_.lastSaved;
	proc_handler_t *ph = obs_output_get_proc_handler(output_.get());
	calldata_t cd = {};
	std::filesystem::path p = last_.lastSaved;
	if (ph && proc_handler_call(ph, "get_last_replay", &cd))
		if (const char *s = calldata_string(&cd, "path"); s && *s)
			p = std::filesystem::path(std::u8string(reinterpret_cast<const char8_t *>(s)));
	calldata_free(&cd);
	return p;
}

Status ReplayBuffer::start(const ReplayConfig &cfg)
{
	namespace fs = std::filesystem;
	if (!rt_.onOwnerThread())
		return err("wrong_thread", "Engine calls must run on the thread that created the runtime.");
	info();
	if (output_)
		return err("already_buffering", "The replay buffer is already running.");
	last_ = {};
	seenSaved_ = 0;
	shared_->saved = 0;
	shared_->saving = false;

	std::error_code ec;
	if (!fs::is_directory(cfg.directory, ec))
		return err("invalid_output_path", "The replay folder does not exist. Choose an existing folder.");
	const ContainerSpec *container = findContainer(cfg.container);
	if (!container)
		return err("config_invalid", "Unknown recording format.");
	if (cfg.seconds < 1 || cfg.seconds > 1200 || cfg.maxSizeMb < 16 || cfg.maxSizeMb > 8192)
		return err("config_invalid", "Replay length must be 1-1200 s and the memory limit 16-8192 MB.");
	if (cfg.videoBitrateKbps < 100 || cfg.videoBitrateKbps > 100000 || cfg.audioBitrateKbps < 32 || cfg.audioBitrateKbps > 1024)
		return err("config_invalid", "Video bitrate must be 100-100000 kbps and audio bitrate 32-1024 kbps.");
	if (cfg.filenameFormat.empty() || cfg.filenameFormat.find_first_of("/\\:") != std::string::npos)
		return err("config_invalid", "The file name format must not contain / \\ or : and must not be empty.");
	if (obs_source_t *prog = obs_get_output_source(0))
		obs_source_release(prog);
	else
		return err("no_program", "There is no scene on air to buffer.");

	if (Status st = makeEncoders(cfg.videoEncoderId, cfg.audioEncoderId, cfg.videoBitrateKbps, cfg.audioBitrateKbps, "getup replay", nullptr, venc_, aenc_); !st.ok())
		return st;

	DataRef os(obs_data_create());
	obs_data_set_string(os.get(), "directory", cfg.directory.string().c_str());
	obs_data_set_string(os.get(), "format", cfg.filenameFormat.c_str());
	obs_data_set_string(os.get(), "extension", container->extension);
	if (*container->muxerSettings)
		obs_data_set_string(os.get(), "muxer_settings", container->muxerSettings);
	obs_data_set_bool(os.get(), "allow_spaces", true);
	obs_data_set_int(os.get(), "max_time_sec", cfg.seconds);
	obs_data_set_int(os.get(), "max_size_mb", cfg.maxSizeMb);
	output_.reset(obs_output_create("replay_buffer", "getup replay", os.get(), nullptr));
	if (!output_) {
		venc_.reset();
		aenc_.reset();
		return err("output_unsupported", "The replay buffer output is not available.");
	}
	obs_output_set_video_encoder(output_.get(), venc_.get());
	obs_output_set_audio_encoder(output_.get(), aenc_.get(), 0);

	shared_->phase = kStarting;
	shared_->stopCode = 0;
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
	if (!rt_.onOwnerThread())
		return err("wrong_thread", "Engine calls must run on the thread that created the runtime.");
	if (!output_ || shared_->phase.load() != kBuffering)
		return err("not_buffering", "The replay buffer is not running.");
	if (shared_->saving.load() && nowSec() - shared_->savingSince.load() < kSaveStaleSec)
		return err("save_in_progress", "A replay is still being saved.");
	proc_handler_t *ph = obs_output_get_proc_handler(output_.get());
	calldata_t cd = {};
	const bool ok = ph && proc_handler_call(ph, "save", &cd);
	calldata_free(&cd);
	if (!ok)
		return err("save_failed", "libobs refused to save the replay.");
	// libobs starts the mux on the next data packet; count the save as running from now so a second click cannot overlap it.
	shared_->savingSince = nowSec();
	shared_->saving = true;
	return {};
}

Status ReplayBuffer::stop()
{
	if (!rt_.onOwnerThread())
		return err("wrong_thread", "Engine calls must run on the thread that created the runtime.");
	if (!output_)
		return err("not_buffering", "The replay buffer is not running.");
	for (int from : {kStarting, kBuffering}) {
		int expect = from;
		if (shared_->phase.compare_exchange_strong(expect, kStopping)) {
			obs_output_stop(output_.get());
			break;
		}
	}
	return {};
}

ReplayInfo ReplayBuffer::info()
{
	if (output_) {
		const int saved = shared_->saved.load();
		if (saved != seenSaved_) {
			seenSaved_ = saved;
			last_.lastSaved = lastReplayPath();
		}
		if (shared_->phase.load() == kFinished) {
			if (const int code = shared_->stopCode.load(); code != OBS_OUTPUT_SUCCESS) {
				const char *le = obs_output_get_last_error(output_.get());
				last_.lastError = getup::redactSecrets(le && *le ? le : "The replay buffer stopped with an error.");
			}
			last_.saved = saved;
			reap();
		}
	}
	ReplayInfo r = last_;
	if (output_) {
		switch (shared_->phase.load()) {
		case kStarting: r.state = ReplayState::Starting; break;
		case kBuffering: r.state = ReplayState::Buffering; break;
		default: r.state = ReplayState::Stopping;
		}
		r.saved = shared_->saved.load();
		r.saving = shared_->saving.load() && nowSec() - shared_->savingSince.load() < kSaveStaleSec;
	}
	return r;
}

} // namespace getup::obs
