#include "ObsRuntime.h"

#include "TestSources.h"
#include "Redact.h"
#include "Utf8.h"

#include <obs.h>

#include <dxgi.h>
#include <wrl/client.h>
#include <util/base.h>
#include <util/bmem.h>

#include <algorithm>
#include <iterator>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string_view>

namespace getup::obs {

namespace {

constexpr size_t kFirstLogLines = 1000, kRecentLogLines = 3000;
std::atomic<int> g_lastLeaks{-1};
long g_baseAllocs = 0; // bmem allocations alive before obs_startup (owner thread only)
log_handler_t g_prevHandler = nullptr;
void *g_prevParam = nullptr;

// Plan 1.4 allowlist. Browser, vst, aja, decklink, webrtc, websocket, vlc are never loaded.
const char *const kAllowlist[] = {"image-source", "obs-ffmpeg",     "obs-filters", "obs-outputs", "obs-text",
				  "obs-transitions", "obs-x264",       "obs-nvenc",   "obs-qsv11",   "rtmp-services",
				  "win-capture",     "win-dshow",      "win-wasapi"};

std::string jsonEscape(const std::string &s)
{
	std::string o;
	o.reserve(s.size() + 2);
	for (unsigned char c : s) {
		switch (c) {
		case '"': o += "\\\""; break;
		case '\\': o += "\\\\"; break;
		case '\n': o += "\\n"; break;
		case '\r': o += "\\r"; break;
		case '\t': o += "\\t"; break;
		default:
			if (c < 0x20) {
				char b[8];
				std::snprintf(b, sizeof b, "\\u%04x", c);
				o += b;
			} else {
				o += static_cast<char>(c);
			}
		}
	}
	return o;
}

std::string q(const std::string &s) { return "\"" + jsonEscape(s) + "\""; }

std::string moduleError(int rc)
{
	switch (rc) {
	case MODULE_ERROR: return "module reported an error";
	case MODULE_FAILED_TO_OPEN: return "file missing or failed to open";
	case MODULE_MISSING_EXPORTS: return "missing required exports";
	case MODULE_INCOMPATIBLE_VER: return "incompatible libobs version";
	case MODULE_HARDCODED_SKIP: return "skipped by libobs";
	default: return "open failed (" + std::to_string(rc) + ")";
	}
}

} // namespace

// Called on arbitrary libobs threads: format, redact, append under a short lock. No QML, no I/O.
struct LogSink {
	static void callback(int level, const char *fmt, va_list args, void *param)
	{
		char buf[4096];
		va_list copy;
		va_copy(copy, args);
		std::vsnprintf(buf, sizeof buf, fmt, copy);
		va_end(copy);
		auto *rt = static_cast<ObsRuntime *>(param);
		SYSTEMTIME t;
		GetLocalTime(&t);
		char time[16];
		std::snprintf(time, sizeof time, "%02d:%02d:%02d.%03d ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
		std::string line = time + std::string(level <= LOG_ERROR ? "error: " : level <= LOG_WARNING ? "warning: " : "") + getup::redactSecrets(buf);
		std::lock_guard<std::mutex> lock(rt->logMutex_);
		++rt->logged_;
		if (rt->log_.size() < kFirstLogLines)
			return rt->log_.push_back(std::move(line));
		rt->recent_.push_back(std::move(line));
		if (rt->recent_.size() > kRecentLogLines)
			rt->recent_.pop_front();
	}
};

ObsRuntime::ObsRuntime(RuntimeConfig config) : config_(std::move(config)), owner_(std::this_thread::get_id()) {}

int ObsRuntime::lastShutdownLeakCount() { return g_lastLeaks.load(); }

std::vector<std::string> ObsRuntime::logLines(size_t *seen) const
{
	std::lock_guard<std::mutex> lock(logMutex_);
	const size_t from = seen ? *seen : 0, late = (std::max)(from, log_.size()), kept = logged_ - recent_.size(); // recent_[0] is line number kept
	std::vector<std::string> out;
	if (from < log_.size())
		out.assign(log_.begin() + from, log_.end());
	if (kept > late)
		out.push_back("[" + std::to_string(kept - late) + " lines left out]");
	for (size_t i = (std::max)(late, kept); i < logged_; ++i)
		out.push_back(recent_[i - kept]);
	if (seen)
		*seen = logged_;
	return out;
}

Result<std::unique_ptr<ObsRuntime>> ObsRuntime::create(const RuntimeConfig &config)
{
	namespace fs = std::filesystem;
	ObsRuntime *live = nullptr; // set once libobs is started so failures can carry the log tail
	auto fail = [&live](std::string code, std::string msg) {
		Result<std::unique_ptr<ObsRuntime>> r{std::nullopt, Error{std::move(code), std::move(msg), {}}};
		if (live) {
			const auto lines = live->logLines();
			const size_t from = lines.size() > 12 ? lines.size() - 12 : 0;
			r.error.logTail.assign(lines.begin() + from, lines.end());
		}
		return r;
	};

	const fs::path bin = config.stageRoot / "bin" / "64bit";
	if (!fs::exists(bin / "obs.dll") || !fs::exists(config.stageRoot / "data" / "libobs" / "default.effect"))
		return fail("runtime_missing", "Staged OBS runtime not found under the stage root; run scripts/stage-runtime.ps1.");
	if (config.width == 0 || config.height == 0 || config.fpsNum == 0 || config.fpsDen == 0)
		return fail("config_invalid", "Video dimensions and frame rate must be non-zero.");

	// libobs (obs-windows.c) resolves core data as ../../data/libobs relative to the *current
	// directory*, and the Windows frontend always runs from bin/64bit. Do the same.
	std::error_code cwdEc;
	fs::current_path(bin, cwdEc);
	if (cwdEc)
		return fail("runtime_missing", "Cannot enter the runtime directory: " + cwdEc.message());

	std::unique_ptr<ObsRuntime> rt(new ObsRuntime(config));
	live = rt.get();

	g_baseAllocs = bnum_allocs();
	base_get_log_handler(&g_prevHandler, &g_prevParam);
	base_set_log_handler(&LogSink::callback, rt.get());

	// With / in every path given to libobs: it takes the name of a module from what comes after the last one, and that names its folder here.
	const fs::path cache = config.cacheDir.empty() ? config.stageRoot / "cache" : config.cacheDir;
	std::error_code cacheEc;
	fs::create_directories(cache, cacheEc); // a module makes only its own folder in it. Without one it uses the lists that came with it
	if (!obs_startup("en-US", toUtf8(cache.generic_wstring()).c_str(), nullptr)) {
		base_set_log_handler(g_prevHandler, g_prevParam);
		return fail("engine_start_failed", "obs_startup failed.");
	}
	rt->started_ = true; // from here the destructor must call obs_shutdown

	obs_video_info ovi{};
	ovi.graphics_module = "libobs-d3d11";
	ovi.fps_num = config.fpsNum;
	ovi.fps_den = config.fpsDen;
	ovi.base_width = ovi.output_width = config.width;
	ovi.base_height = ovi.output_height = config.height;
	ovi.output_format = VIDEO_FORMAT_NV12;
	ovi.adapter = config.adapter;
	ovi.gpu_conversion = true;
	ovi.colorspace = VIDEO_CS_709;
	ovi.range = VIDEO_RANGE_PARTIAL;
	ovi.scale_type = OBS_SCALE_BICUBIC;
	switch (obs_reset_video(&ovi)) {
	case OBS_VIDEO_SUCCESS: break;
	case OBS_VIDEO_NOT_SUPPORTED:
		return fail("graphics_unsupported", "The selected GPU adapter does not support the required Direct3D 11 features.");
	case OBS_VIDEO_MODULE_NOT_FOUND:
		return fail("graphics_module_missing", "libobs-d3d11 could not be loaded from the staged runtime.");
	case OBS_VIDEO_INVALID_PARAM: return fail("config_invalid", "Video parameters were rejected by libobs.");
	default: return fail("graphics_failed", "Video initialization failed.");
	}

	obs_audio_info oai{};
	oai.samples_per_sec = 48000;
	oai.speakers = SPEAKERS_STEREO;
	if (!obs_reset_audio(&oai))
		return fail("audio_failed", "Audio initialization failed (48 kHz stereo).");

	registerTestSources();

	std::vector<std::string> names(std::begin(kAllowlist), std::end(kAllowlist));
	names.insert(names.end(), config.extraOptionalModules.begin(), config.extraOptionalModules.end());
	for (const std::string &name : names) {
		ModuleStatus st;
		st.name = name;
		st.required = std::find(config.requiredModules.begin(), config.requiredModules.end(), st.name) !=
			      config.requiredModules.end();
		const fs::path dir = config.stageRoot / "core" / name;
		const fs::path dll = dir / (st.name + ".dll");
		if (!fs::exists(dll)) {
			st.detail = "not staged";
		} else {
			obs_module_t *mod = nullptr;
			const int rc = obs_open_module(&mod, toUtf8(dll.generic_wstring()).c_str(), toUtf8((dir / "data").generic_wstring()).c_str());
			if (rc != MODULE_SUCCESS) {
				st.detail = moduleError(rc);
			} else if (!obs_init_module(mod)) {
				st.detail = "obs_init_module returned false";
			} else {
				st.loaded = true;
			}
		}
		rt->modules_.push_back(st);
	}
	obs_post_load_modules();

	for (const std::string &req : config.requiredModules) {
		const auto it = std::find_if(rt->modules_.begin(), rt->modules_.end(), [&](const ModuleStatus &m) { return m.name == req; });
		if (it == rt->modules_.end())
			return fail("module_missing", "Required module '" + req + "' is not in the module allowlist.");
		if (!it->loaded)
			return fail("module_missing", "Required module '" + req + "' did not load: " + it->detail);
	}

	return {std::move(rt), {}};
}

Error ObsRuntime::resetVideo(uint32_t width, uint32_t height, uint32_t fpsNum, uint32_t fpsDen)
{
	if (!onOwnerThread())
		return Error{"wrong_thread", "Video settings can only change from the engine owner thread.", {}};
	if (width < 320 || width > 7680 || height < 240 || height > 4320 || width % 2 || height % 2)
		return Error{"config_invalid", "The canvas must be 320x240 to 7680x4320, with even sizes.", {}};
	if (fpsNum == 0 || fpsDen == 0 || double(fpsNum) / fpsDen > 240.0 || double(fpsNum) / fpsDen < 1.0)
		return Error{"config_invalid", "The frame rate must be between 1 and 240.", {}};
	obs_video_info ovi{};
	if (!obs_get_video_info(&ovi))
		return Error{"graphics_failed", "The video pipeline is not running.", {}};
	if (ovi.base_width == width && ovi.base_height == height && ovi.fps_num == fpsNum && ovi.fps_den == fpsDen)
		return {};
	ovi.base_width = ovi.output_width = width;
	ovi.base_height = ovi.output_height = height;
	ovi.fps_num = fpsNum;
	ovi.fps_den = fpsDen;
	switch (obs_reset_video(&ovi)) {
	case OBS_VIDEO_SUCCESS:
		config_.width = width;
		config_.height = height;
		config_.fpsNum = fpsNum;
		config_.fpsDen = fpsDen;
		return {};
	case OBS_VIDEO_CURRENTLY_ACTIVE: return Error{"video_active", "Stop the recording and the stream before changing the video settings.", {}};
	case OBS_VIDEO_INVALID_PARAM: return Error{"config_invalid", "The video settings were rejected by the graphics engine.", {}};
	default: return Error{"graphics_failed", "The video settings could not be applied; the previous ones are still active.", {}};
	}
}

ObsRuntime::~ObsRuntime()
{
	if (started_) {
		// Destroying a scene queues destruction of its sources, which obs_shutdown's single wait does
		// not cover; a tone thread outliving the audio engine crashed there. Drain until stable.
		for (int i = 0; i < 5 && liveTestSources() > 0; ++i)
			obs_wait_for_destroy_queue();
		if (liveTestSources() > 0)
			blog(LOG_ERROR, "GetUp: %d fixture source(s) still alive at shutdown", liveTestSources());
		obs_shutdown(); // last call; all handles must already be released by the caller
		g_lastLeaks = static_cast<int>(bnum_allocs() - g_baseAllocs); // bmem blocks still alive vs. before startup
	}
	base_set_log_handler(g_prevHandler, g_prevParam);
}

ObsRuntime::Load ObsRuntime::load()
{
	obs_enum_canvases([](void *p, obs_canvas_t *c) {
		auto &self = *static_cast<ObsRuntime *>(p);
		uint32_t &before = self.skippedOf_[obs_canvas_get_flags(c) & MAIN ? 0 : 1];
		const uint32_t now = obs_canvas_video_active(c) ? video_output_get_skipped_frames(obs_canvas_get_video(c)) : 0;
		self.skipped_ += now < before ? now : now - before;
		before = now;
		return true;
	}, this);
	return {obs_get_average_frame_time_ns() / 1e6, obs_get_frame_interval_ns() / 1e6, obs_get_total_frames(), obs_get_lagged_frames(), skipped_, obs_get_active_fps()};
}

std::string ObsRuntime::capabilitiesJson() const
{
	std::string j = "{\n";
	j += "  \"engineVersion\": " + q(obs_get_version_string()) + ",\n";

	obs_video_info ovi{};
	if (obs_get_video_info(&ovi)) {
		j += "  \"video\": {\"width\": " + std::to_string(ovi.base_width) + ", \"height\": " + std::to_string(ovi.base_height) +
		     ", \"fpsNum\": " + std::to_string(ovi.fps_num) + ", \"fpsDen\": " + std::to_string(ovi.fps_den) +
		     ", \"adapterIndex\": " + std::to_string(ovi.adapter) + "},\n";
	}
	j += "  \"engineLog\": [";
	const auto lines = logLines();
	for (size_t i = 0; i < lines.size(); ++i)
		j += std::string(i ? ", " : "") + q(lines[i]);
	j += "],\n";

	j += "  \"modules\": [";
	for (size_t i = 0; i < modules_.size(); ++i) {
		const auto &m = modules_[i];
		j += std::string(i ? ", " : "") + "{\"name\": " + q(m.name) + ", \"required\": " + (m.required ? "true" : "false") +
		     ", \"loaded\": " + (m.loaded ? "true" : "false") + ", \"detail\": " + q(m.detail) + "}";
	}
	j += "],\n";

	auto list = [&j](const char *key, bool (*enumFn)(size_t, const char **), bool last = false) {
		j += std::string("  \"") + key + "\": [";
		const char *id = nullptr;
		bool first = true;
		for (size_t i = 0; enumFn(i, &id); ++i) {
			if (std::string_view(id).starts_with("getup_test_")) // fixtures are not product capabilities
				continue;
			j += std::string(first ? "" : ", ") + q(id);
			first = false;
		}
		j += last ? "]\n" : "],\n";
	};
	list("inputs", obs_enum_input_types);
	list("filters", obs_enum_filter_types);
	list("transitions", obs_enum_transition_types);
	list("outputs", obs_enum_output_types);
	list("services", obs_enum_service_types);

	j += "  \"encoders\": [";
	const char *id = nullptr;
	for (size_t i = 0; obs_enum_encoder_types(i, &id); ++i) {
		const char *codec = obs_get_encoder_codec(id);
		j += std::string(i ? ", " : "") + "{\"id\": " + q(id) + ", \"codec\": " + q(codec ? codec : "") + ", \"type\": " +
		     q(obs_get_encoder_type(id) == OBS_ENCODER_VIDEO ? "video" : "audio") + "}";
	}
	j += "]\n}\n";
	return j;
}

std::vector<GpuAdapter> listGpuAdapters()
{
	std::vector<GpuAdapter> out;
	Microsoft::WRL::ComPtr<IDXGIFactory1> factory;
	if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))))
		return out;
	Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
	for (UINT i = 0; factory->EnumAdapters1(i, &adapter) == S_OK; ++i, adapter.Reset()) {
		DXGI_ADAPTER_DESC1 d{};
		adapter->GetDesc1(&d);
		if (d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)
			continue;
		char name[256]{};
		WideCharToMultiByte(CP_UTF8, 0, d.Description, -1, name, int(sizeof name) - 1, nullptr, nullptr);
		out.push_back({i, name, uint64_t(d.DedicatedVideoMemory) >> 20});
	}
	return out;
}

} // namespace getup::obs
