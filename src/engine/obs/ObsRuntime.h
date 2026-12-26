#pragma once
#include <cstdint>
#include <filesystem>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace getup::obs {

// Structured, sanitized error (PLAN 2.2). code is stable for tests and UI mapping.
struct Error {
	std::string code;
	std::string message;
	std::vector<std::string> logTail; // last sanitized libobs log lines at failure time
};

template<class T> struct Result {
	std::optional<T> value;
	Error error;
	explicit operator bool() const { return value.has_value(); }
};

struct RuntimeConfig {
	std::filesystem::path stageRoot; // contains bin/64bit, data, core (scripts/stage-runtime.ps1)
	std::filesystem::path cacheDir;  // where the modules keep what they download and measure. Empty: stageRoot/cache, for the tests
	uint32_t width = 1920;
	uint32_t height = 1080;
	uint32_t fpsNum = 60;
	uint32_t fpsDen = 1;
	uint32_t adapter = 0; // DXGI index; hybrid laptops: see docs/progress.md
	// Modules that must load for startup to succeed; the rest of the allowlist is optional.
	std::vector<std::string> requiredModules = {"obs-ffmpeg", "obs-x264", "obs-transitions"}; // transitions: the program channel is a transition source
	// Optional modules tried in addition to the built-in allowlist (a missing one is reported, not fatal).
	std::vector<std::string> extraOptionalModules;
};

// A DXGI graphics adapter; `index` is what RuntimeConfig::adapter and libobs use (IDXGIFactory1::EnumAdapters1 order).
struct GpuAdapter {
	uint32_t index = 0;
	std::string name;
	uint64_t vramMb = 0;
};
std::vector<GpuAdapter> listGpuAdapters(); // software adapters (Microsoft Basic Render Driver) are not listed

struct ModuleStatus {
	std::string name;
	bool required = false;
	bool loaded = false;
	std::string detail;
};

// Owns the single libobs process context. All calls must come from the creating
// thread (PLAN 2.4: one serialized engine owner); libobs worker threads only push
// sanitized log lines into a mutex-guarded buffer.
class ObsRuntime {
public:
	// error.code "graphics_unsupported" means no usable D3D11 adapter: callers treat it as a capability SKIP.
	static Result<std::unique_ptr<ObsRuntime>> create(const RuntimeConfig &config);
	~ObsRuntime();
	ObsRuntime(const ObsRuntime &) = delete;
	ObsRuntime &operator=(const ObsRuntime &) = delete;

	bool onOwnerThread() const { return std::this_thread::get_id() == owner_; }
	const RuntimeConfig &config() const { return config_; }

	// Changes the canvas (base = output size) and frame rate while running. libobs refuses it while any encoder or output is
	// using the video pipeline ("video_active"); nothing changes in that case. Sources keep their pixel transforms.
	// width/height 320..7680 x 240..4320 and even (NV12); fps = num/den.
	Error resetVideo(uint32_t width, uint32_t height, uint32_t fpsNum, uint32_t fpsDen);
	const std::vector<ModuleStatus> &modules() const { return modules_; }

	// Machine-readable, non-secret capability report (PLAN 1.4 / P01-02).
	std::string capabilitiesJson() const;

	// How the computer keeps up. The counters only tell something compared with those of a moment before.
	struct Load {
		double frameMs = 0, budgetMs = 0; // drawing one frame, and the time there is for it
		uint32_t frames = 0;
		uint32_t late = 0;    // not drawn in time: the graphics card
		uint32_t skipped = 0; // the encoders were not ready for it, in the horizontal and the vertical picture. The one before is sent again
		double fps = 0;       // drawn in the last second
	};
	Load load();

	// The log of libobs with its times, redacted: the first lines, the latest ones, and how many were left out between them.
	// With seen, only what came after that many lines; seen is updated.
	std::vector<std::string> logLines(size_t *seen = nullptr) const;

	// Memory leaks libobs reported at the end of the previous shutdown in this process, -1 if none yet.
	static int lastShutdownLeakCount();

private:
	explicit ObsRuntime(RuntimeConfig config);

	RuntimeConfig config_;
	std::thread::id owner_;
	std::vector<ModuleStatus> modules_;
	mutable std::mutex logMutex_;
	std::vector<std::string> log_;   // how it started
	std::deque<std::string> recent_; // once log_ is full
	size_t logged_ = 0;
	uint32_t skipped_ = 0, skippedOf_[2] = {}; // libobs starts from 0 again, for each picture, with the first encoder that uses it
	bool started_ = false;

	friend struct LogSink; // libobs log callback (ObsRuntime.cpp)
};

} // namespace getup::obs
