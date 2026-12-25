#pragma once
#include "ObsRefs.h"
#include "ObsRuntime.h"
#include "Studio.h" // Status

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace getup::obs {

struct ServerOption {
	std::string label, url;
};

// Service presets come from the staged rtmp-services data (the `common` ones, like OBS's default list), and TikTok, which it does not have.
std::vector<std::string> listStreamServices();
// Ingest servers of one preset ("Twitch", "YouTube - RTMPS", ...). Empty when the name is not a preset, or its address is typed (TikTok).
// keyPage: the page of the platform with the stream key, "" when it is not known.
std::vector<ServerOption> listStreamServers(const std::string &service, std::string *keyPage = nullptr);
// "" when the destination is fine; otherwise a user-facing warning (plaintext RTMP to a non-loopback host).
std::string streamServerWarning(const std::string &server);
// Host part of an RTMP(S) URL, without credentials, path or query: safe to show.
std::string streamServerHost(const std::string &server);

struct StreamConfig {
	std::string service;  // "" = custom server (rtmp_custom); otherwise one of listStreamServices()
	std::string server;   // rtmp:// or rtmps:// URL
	std::string key;      // never logged, never put in an error; the caller decides if and where it is stored
	std::string videoEncoderId = "obs_x264";
	std::string audioEncoderId = "ffmpeg_aac";
	int videoBitrateKbps = 6000; // CBR
	int audioBitrateKbps = 160;
	int delaySec = 0;            // 0-900; libobs holds the encoded packets back for this long
	int reconnectRetries = 20;   // 0 = give up at the first drop
	int reconnectSec = 2;        // first wait; libobs grows it up to its own cap
	bool bandwidthTest = false;  // Twitch only: it takes the stream and shows it to nobody
	obs_canvas_t *canvas = nullptr; // the picture to send, borrowed from Studio::verticalCanvas(). Null: the horizontal one
};

// The address and the key as the server gets them.
struct StreamTarget {
	std::string server, key;
};
StreamTarget streamTarget(const StreamConfig &cfg);

// What the chosen service does with the settings. error: it does not take them and such a stream does not start. note: it starts with a lower bitrate.
struct StreamProfileCheck {
	std::string error, note;
	int videoKbps = 0, audioKbps = 0; // what is really sent; 0 with an error
	std::string encoding;             // the same text for streams that share one video encoder
	bool h264 = true;
};
StreamProfileCheck checkStreamProfile(const StreamConfig &cfg);
// Streams should not take more than this part of the upload: the rest is for bad moments (PLAN 5.2).
constexpr double kUploadShare = 0.75;
// The video bitrate, in steps of 100 kbps, with which that many streams fit in it. 0 when it would be under 1000, a poor picture at any size.
int videoKbpsThatFits(int uploadMbps, int streams, int audioKbpsOfAll);
// The encoders of a stream with this configuration: those of the streams, recordings and replays that already use the same settings, or
// new ones that the next to ask will get. It does not matter who starts first, and they last as long as anybody uses them.
Status makeStreamEncoders(const StreamConfig &cfg, EncoderRef &video, EncoderRef &audio, size_t audioMixer = 0);
// Those encoders, open but idle. Whoever starts several streams at once holds these of all of them first: opening one can freeze the ones
// that already run for a second (QuickSync). Empty when they cannot be opened: start() then says why.
struct OpenEncoders {
	EncoderRef video, audio;
	OutputRef opener; // libobs opens encoders through an output. It never starts.
};
OpenEncoders openStreamEncoders(const StreamConfig &cfg);
// What start() would refuse before it connects: address, key, service, codecs, numbers. Starts nothing.
Status checkStreamConfig(const StreamConfig &cfg);

enum class StreamState { Idle, Connecting, Live, Reconnecting, Stopping };

struct StreamInfo {
	StreamState state = StreamState::Idle;
	double seconds = 0;    // since the server accepted the stream; 0 before
	uint64_t bytes = 0;
	double kbps = 0;       // outgoing, averaged between two info() calls at least one second apart
	int frames = 0, droppedFrames = 0;
	float congestion = 0;  // 0-1, libobs' own measure
	int connectMs = 0;
	int reconnects = 0;    // times the connection dropped and libobs retried, this session
	int attempt = 0;       // Reconnecting: the current try, from 1
	bool cancelling = false; // Stopping, asked while there was no connection: ends with the attempt, up to ~30 s if the server is silent
	std::string lastError; // set when the last session ended badly or could not start; cleared by start()
	int stopCode = 0;      // OBS_OUTPUT_* of the last finished session
};

// Sends the program channel to one RTMP(S) server through libobs' own rtmp_output. Same threading contract as
// Recorder: start/stop never block, libobs signals only set atomics, the owner thread reaps in info().
// One Streamer per destination. Streams with the same quality share their encoders (makeEncoders); the connections are independent.
class Streamer {
public:
	explicit Streamer(ObsRuntime &runtime);
	~Streamer();
	Streamer(const Streamer &) = delete;
	Streamer &operator=(const Streamer &) = delete;

	Status start(const StreamConfig &cfg);
	// Never blocks. Also cancels pending reconnect attempts. While the first connection is still being made libobs
	// can only give up when that attempt ends (immediately if refused, up to ~30 s if the server stays silent), so the
	// state reads Stopping until then.
	Status stop();
	StreamInfo info();
	bool active() { return info().state != StreamState::Idle; }

private:
	struct Shared {
		std::atomic<int> phase{0};
		std::atomic<int> stopCode{0};
		std::atomic<int> reconnects{0};
		std::atomic<int> attempt{0};
		std::atomic<int64_t> liveMs{0}; // 0: not accepted yet
	};
	static void onStart(void *shared, calldata_t *);
	static void onStop(void *shared, calldata_t *);
	static void onReconnect(void *shared, calldata_t *);
	static void onReconnected(void *shared, calldata_t *);
	Status begin(const StreamConfig &cfg);
	void reap();
	double uptime() const;
	void requestStop(); // owner thread: moves to Stopping and asks libobs to stop from a helper thread
	Status err(const char *code, std::string msg) const;

	ObsRuntime &rt_;
	std::unique_ptr<Shared> shared_;
	EncoderRef venc_, aenc_;
	ServiceRef service_;
	OutputRef output_;
	OutputRef keep_; // goes nowhere: holds the encoders on from start() to the end, see start()
	std::thread stopper_; // libobs' stop joins the connect thread, so it must not run on the UI thread
	StreamInfo last_;
	std::string servicePreset_; // of the current or last session, for its errors
	int64_t rateMs_ = 0;
	uint64_t rateBytes_ = 0;
	double kbps_ = 0;
	bool cancelling_ = false;
};

} // namespace getup::obs
