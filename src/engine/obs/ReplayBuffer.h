#pragma once
#include "ObsRefs.h"
#include "ObsRuntime.h"
#include "Studio.h" // Status

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>

namespace getup::obs {

struct StreamConfig;

struct ReplayConfig {
	std::filesystem::path directory;                          // must exist
	std::string filenameFormat = "Replay %CCYY-%MM-%DD %hh-%mm-%ss"; // OBS filename tokens
	std::string container = "mp4";                            // a key of containers()
	int seconds = 30;                                         // how much of the past is kept (1-1200)
	std::string videoEncoderId = "obs_x264";
	std::string audioEncoderId = "ffmpeg_aac";
	int videoBitrateKbps = 6000;
	int audioBitrateKbps = 160;
	std::shared_ptr<const StreamConfig> sameAsStream;         // use the encoders of this stream instead of those four, and its canvas
	obs_canvas_t *canvas = nullptr;                           // the picture to keep, borrowed from Studio::verticalCanvas(). Null: the horizontal one
};

// Memory limit of a buffer with these settings, in MB: its encoded size plus headroom. start() refuses a buffer that would
// take more than half of the free memory.
int replayMemoryMb(int seconds, int videoKbps, int audioKbps);

enum class ReplayState { Idle, Starting, Buffering, Stopping };

struct ReplayInfo {
	ReplayState state = ReplayState::Idle;
	double buffered = 0;    // seconds of the past held right now
	bool saving = false;    // a save is being written or checked
	int saved = 0;          // files written and read back since start()
	int failed = 0;         // saves since start() that left no usable file; saveError says why the last one did
	std::filesystem::path lastSaved;
	double lastSeconds = 0; // real length of lastSaved: a clip starts at a keyframe, so it differs from the configured length
	std::string saveError;
	std::string lastError;  // set when the buffer itself ended badly or could not start
};

// Keeps the last N seconds of the program output encoded in memory (libobs' `replay_buffer` output) and writes them to a
// new file on demand. Same threading rules as Recorder: the owner thread reaps in info(), which must be polled while the
// buffer runs. A save counts only after libobs has closed the file and it was read back to its end.
class ReplayBuffer {
public:
	explicit ReplayBuffer(ObsRuntime &runtime);
	~ReplayBuffer(); // close()
	ReplayBuffer(const ReplayBuffer &) = delete;
	ReplayBuffer &operator=(const ReplayBuffer &) = delete;

	Status start(const ReplayConfig &cfg);
	Status save(); // refused while another save is running; never replaces an existing file
	Status stop(); // lets a running save finish first
	void close();  // stop() and wait for the end, up to 20 s; info() then reports a save that was still running
	ReplayInfo info();

private:
	struct Shared {
		std::atomic<int> phase{0}; // 0 idle, 1 starting, 2 buffering, 3 stopping, 4 finished (owner must reap)
		std::atomic<int> stopCode{0};
		std::atomic<int64_t> startMs{0};
		std::atomic<int> save{0}; // 0 none, 1 asked, 2 being written, 3 being checked, 4 done (owner must collect)
		std::filesystem::path target;       // owner writes it before 1, the muxer thread reads it in 3
		std::optional<double> clipSeconds;  // the muxer thread writes it in 3, the owner reads it in 4
	};
	static void onStart(void *shared, calldata_t *);
	static void onStop(void *shared, calldata_t *);
	static void onSaving(void *shared, calldata_t *);
	static void onSaved(void *shared, calldata_t *);
	void collectSave();
	bool muxing() const;
	void reap();
	Status err(const char *code, std::string msg) const;

	ObsRuntime &rt_;
	std::unique_ptr<Shared> shared_;
	EncoderRef venc_, aenc_;
	OutputRef output_;
	ReplayConfig cfg_;
	ReplayInfo last_;
	int memoryMb_ = 0;
	bool stopWanted_ = false;
	int64_t muxEndedMs_ = 0;
};

} // namespace getup::obs
