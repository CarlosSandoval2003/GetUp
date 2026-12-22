#pragma once
#include "ObsRefs.h"
#include "ObsRuntime.h"
#include "Studio.h" // Status

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>

namespace getup::obs {

struct ReplayConfig {
	std::filesystem::path directory;                          // must exist
	std::string filenameFormat = "Replay %CCYY-%MM-%DD %hh-%mm-%ss"; // OBS filename tokens
	std::string container = "mp4";                            // mkv | mp4 | mov
	int seconds = 20;                                         // how much of the past is kept (1-1200)
	int maxSizeMb = 512;                                      // memory cap of the buffer
	std::string videoEncoderId = "obs_x264";
	std::string audioEncoderId = "ffmpeg_aac";
	int videoBitrateKbps = 6000;
	int audioBitrateKbps = 160;
};

enum class ReplayState { Idle, Starting, Buffering, Stopping };

struct ReplayInfo {
	ReplayState state = ReplayState::Idle;
	int saved = 0;          // files written since start()
	bool saving = false;    // a save is being muxed right now
	std::filesystem::path lastSaved;
	std::string lastError;
};

// Keeps the last N seconds of the program output encoded in memory (libobs' `replay_buffer` output) and writes them to a
// file on demand. Same threading rules as Recorder: libobs signals only touch atomics, the owner thread reaps in info().
class ReplayBuffer {
public:
	explicit ReplayBuffer(ObsRuntime &runtime);
	~ReplayBuffer();
	ReplayBuffer(const ReplayBuffer &) = delete;
	ReplayBuffer &operator=(const ReplayBuffer &) = delete;

	Status start(const ReplayConfig &cfg);
	Status save(); // the buffered tail goes to a new file; refused while a save is running or before a keyframe is buffered
	Status stop();
	ReplayInfo info();

private:
	struct Shared {
		std::atomic<int> phase{0}; // 0 idle, 1 starting, 2 buffering, 3 stopping, 4 finished (owner must reap)
		std::atomic<int> stopCode{0};
		std::atomic<int> saved{0};
		std::atomic<bool> saving{false};
		std::atomic<int64_t> savingSince{0};
	};
	static void onStart(void *shared, calldata_t *);
	static void onStop(void *shared, calldata_t *);
	static void onSaving(void *shared, calldata_t *);
	static void onSaved(void *shared, calldata_t *);
	void reap();
	Status err(const char *code, std::string msg) const;
	std::filesystem::path lastReplayPath() const;

	ObsRuntime &rt_;
	std::unique_ptr<Shared> shared_;
	EncoderRef venc_, aenc_;
	OutputRef output_;
	ReplayInfo last_;
	int seenSaved_ = 0;
};

} // namespace getup::obs
