#pragma once
#include "ObsRefs.h"
#include "ObsRuntime.h"
#include "Studio.h" // Status

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace getup::obs {

struct StreamConfig;

struct EncoderOption {
	std::string id, label;
};
// Registered, non-deprecated, non-internal encoders of the runtime (what the user may pick). Video or audio.
std::vector<EncoderOption> listEncoders(bool video);

// Recording containers GetUp offers: key -> file extension and libobs muxer flags. Fragmented MP4 survives a crash (the file stays
// playable up to the last fragment); FLV carries one audio track only.
struct ContainerSpec {
	const char *key, *label, *extension, *muxerSettings; // muxerSettings may be empty
	bool multiTrack;
};
const std::vector<ContainerSpec> &containers();
const ContainerSpec *findContainer(const std::string &key);

struct RecorderConfig {
	std::filesystem::path directory;                    // must exist
	std::string filenameFormat = "%CCYY-%MM-%DD %hh-%mm-%ss"; // OBS filename tokens, expanded by libobs
	bool spaceFreeNames = false;                        // OBS "Generate file name without space"
	std::string container = "mkv";                      // a key of containers()
	int tracks = 1;                                     // audio tracks to record, bit i = track i+1 (1-63); strips choose theirs in the mixer
	std::string videoEncoderId = "obs_x264";
	std::string audioEncoderId = "ffmpeg_aac";
	int videoBitrateKbps = 6000;                        // CBR
	int audioBitrateKbps = 160;
	std::shared_ptr<const StreamConfig> sameAsStream;   // use the encoders of this stream instead of those four, and its canvas; no pause then
	obs_canvas_t *canvas = nullptr;                     // the picture to record, borrowed from Studio::verticalCanvas(). Null: the horizontal one
	uint64_t lowSpaceBytes = 2ull * 1024 * 1024 * 1024; // RecorderInfo::lowSpace below this much free space
	int stallStopMs = 5000; // a stop still running after this long may be forced by calling stop() again
};

// Validates both encoder ids and creates a CBR video encoder (2 s keyframes) plus an audio encoder bound to the engine's
// audio and to the picture of `canvas` (null: the horizontal one). `service` (streams only) adjusts the settings first, as OBS does. Streams whose settings end up equal get the same encoder,
// so each picture is encoded once for all of them, and the sound once for both pictures; each caller holds a reference and never changes the encoder. Without a service it is a
// new one, which its owner may pause.
Status makeEncoders(const std::string &videoId, const std::string &audioId, int videoKbps, int audioKbps, const char *name,
		    obs_service_t *service, EncoderRef &video, EncoderRef &audio, size_t audioMixer = 0, obs_canvas_t *canvas = nullptr);
// The settings makeEncoders gives them. Equal ones, for the same encoder id, mean a shared encoder.
struct EncoderSettings {
	DataRef video, audio;
};
EncoderSettings encoderSettings(const std::string &videoId, const std::string &audioId, int videoKbps, int audioKbps, obs_service_t *service);

enum class RecorderState { Idle, Starting, Recording, Stopping, Paused };

struct RecorderInfo {
	RecorderState state = RecorderState::Idle;
	std::filesystem::path path; // the file being written, or the last one written
	double seconds = 0; // media time: from the output's start signal, pauses excluded
	uint64_t freeBytes = 0; // free space in the recording folder, while a session is open
	bool canPause = false;
	bool lowSpace = false, stalled = false; // stalled: finalizing takes too long, stop() now forces it
	uint64_t bytes = 0;
	int frames = 0, droppedFrames = 0;
	std::string lastError; // set when the last session ended badly or could not start; cleared by start()
	int stopCode = 0;      // OBS_OUTPUT_* of the last finished session
};

// Records the program channel (what is on air) to a local file through libobs' own muxer. Start/stop do not
// block: libobs reports progress from its own threads through signals, which only set atomics here; the owner
// thread observes them in info() and releases the libobs objects there. Owner-thread only, like Studio.
// Create after ObsRuntime; destroy before it (the destructor finalizes an active recording, up to 20 s).
class Recorder {
public:
	explicit Recorder(ObsRuntime &runtime);
	~Recorder();
	Recorder(const Recorder &) = delete;
	Recorder &operator=(const Recorder &) = delete;

	Status start(const RecorderConfig &cfg);
	// Both files or neither. The encoders of the two are open before the first one writes: opening one can freeze the ones that run for a second.
	static Status startBoth(Recorder &a, const RecorderConfig &forA, Recorder &b, const RecorderConfig &forB);
	Status stop(); // asks the output to finish; Idle is reported by info() once the file is closed
	Status pause(bool on); // while Recording (or Paused, to resume); refused if the output cannot pause
	RecorderInfo info();
	bool active() { return info().state != RecorderState::Idle; }

private:
	struct Shared { // touched by libobs signal threads
		std::atomic<int> phase{0}; // 0 idle, 1 starting, 2 recording, 3 stopping, 4 finished (owner must reap)
		std::atomic<int> stopCode{0};
		std::atomic<int64_t> startMs{0}, stopMs{0}; // when libobs signalled start / stop
	};
	static void onStart(void *shared, calldata_t *); // libobs signal threads: atomics only
	static void onStop(void *shared, calldata_t *);
	Status open(const RecorderConfig &cfg); // everything up to the encoders; begin() or reap() must follow
	Status begin();
	Status startFailed();
	void reap(); // owner thread: release output + encoders after a finished session
	Status err(const char *code, std::string msg) const;

	ObsRuntime &rt_;
	std::unique_ptr<Shared> shared_;
	EncoderRef venc_, aenc_;
	std::vector<EncoderRef> extraAudio_; // tracks beyond the first
	OutputRef output_;
	RecorderInfo last_;
	double elapsed() const; // seconds recorded so far
	void settlePause() const; // call before anything that unpauses
	int64_t pauseMs_ = 0, pausedTotalMs_ = 0, stopAskedMs_ = 0; // owner thread
	bool sharesStream_ = false;
	uint64_t lowSpaceBytes_ = 0;
	int stallStopMs_ = 0;
};

} // namespace getup::obs
