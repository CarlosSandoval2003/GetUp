#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>

#include "CaptureMatrix.h" // pump
#include "DualCanvas.h"
#include "Recorder.h" // encoderSettings
#include "TestSources.h"
#include "Utf8.h"

#include <obs.h>

#include <atomic>
#include <chrono>
#include <cstdio>

using namespace getup::obs;
namespace fs = std::filesystem;

namespace {

constexpr int kRunning = 1000; // no OBS_OUTPUT_* has this value

// One canvas being recorded.
class Take {
public:
	~Take() { stop(); }
	bool start(const fs::path &file, video_t *video, const std::string &encoderId, obs_encoder_t *audio)
	{
		std::error_code ec;
		if (fs::exists(file, ec))
			return std::fprintf(stderr, "%s already exists\n", file.string().c_str()), false;
		const EncoderSettings s = encoderSettings(encoderId, "ffmpeg_aac", 6000, 160, nullptr);
		video_.reset(obs_video_encoder_create(encoderId.c_str(), "getup dual video", s.video.get(), nullptr));
		DataRef os(obs_data_create());
		obs_data_set_string(os.get(), "path", getup::toUtf8(file).c_str());
		output_.reset(obs_output_create("ffmpeg_muxer", "getup dual", os.get(), nullptr));
		if (!video_ || !output_)
			return false;
		obs_encoder_set_video(video_.get(), video);
		obs_output_set_video_encoder(output_.get(), video_.get());
		obs_output_set_audio_encoder(output_.get(), audio, 0);
		signal_handler_connect(obs_output_get_signal_handler(output_.get()), "stop", onStop, this);
		code_ = kRunning;
		if (obs_output_start(output_.get()))
			return true;
		const char *why = obs_output_get_last_error(output_.get());
		std::fprintf(stderr, "could not start: %s\n", why ? why : "no reason given");
		code_ = OBS_OUTPUT_ERROR;
		return false;
	}
	bool running() const { return output_ && code_ == kRunning; }
	bool stop() // true when the file was finished well
	{
		if (!output_)
			return false;
		if (code_ == kRunning)
			obs_output_stop(output_.get());
		for (int i = 0; i < 400 && code_ == kRunning; ++i)
			pump(50);
		const bool ok = code_ == OBS_OUTPUT_SUCCESS;
		signal_handler_disconnect(obs_output_get_signal_handler(output_.get()), "stop", onStop, this);
		output_.reset();
		video_.reset();
		return ok;
	}

private:
	static void onStop(void *self, calldata_t *cd) { static_cast<Take *>(self)->code_ = int(calldata_int(cd, "code")); }
	EncoderRef video_;
	OutputRef output_;
	std::atomic<int> code_{OBS_OUTPUT_SUCCESS};
};

// The second canvas and its scene. Its sound is not mixed: a source in both is heard once, through the main one.
struct Vertical {
	CanvasRef canvas; // goes after its scene
	SceneRef scene;
	bool open()
	{
		obs_video_info ovi{};
		obs_get_video_info(&ovi); // libobs draws all canvases at the frame rate of the main one
		ovi.base_width = ovi.output_width = 1080;
		ovi.base_height = ovi.output_height = 1920;
		canvas.reset(obs_canvas_create_private("getup vertical", &ovi, ACTIVATE | EPHEMERAL));
		scene.reset(canvas ? obs_canvas_scene_create(canvas.get(), "getup vertical scene") : nullptr);
		if (!scene || !obs_canvas_get_video(canvas.get()))
			return false;
		obs_canvas_set_channel(canvas.get(), 0, obs_scene_get_source(scene.get()));
		return true;
	}
	void close()
	{
		if (canvas)
			obs_canvas_set_channel(canvas.get(), 0, nullptr);
		scene.reset();
		canvas.reset();
	}
	~Vertical() { close(); }
};

obs_sceneitem_t *place(obs_scene_t *scene, obs_source_t *source, float x, float y, float scale, int cropSides = 0)
{
	obs_sceneitem_t *item = obs_scene_add(scene, source); // the scene owns it
	const vec2 pos{x, y}, size{scale, scale};
	const obs_sceneitem_crop crop{cropSides, 0, cropSides, 0};
	obs_sceneitem_set_pos(item, &pos);
	obs_sceneitem_set_scale(item, &size);
	obs_sceneitem_set_crop(item, &crop);
	return item;
}

void setColor(obs_source_t *source, uint32_t abgr)
{
	DataRef s(obs_data_create());
	obs_data_set_int(s.get(), "color", abgr);
	obs_source_update(source, s.get());
}

double cpuSeconds()
{
	FILETIME c, e, k, u;
	GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u);
	const auto s = [](const FILETIME &f) { return double((uint64_t(f.dwHighDateTime) << 32) | f.dwLowDateTime) / 1e7; };
	return s(k) + s(u);
}

} // namespace

int runDualCanvasProbe(ObsRuntime &engine, const DualOptions &o)
{
	int failed = 0;
	auto check = [&](bool ok, const char *what) {
		std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
		failed += !ok;
		return ok;
	};

	// What both canvases show: one of each. "game" is 1920x1080, "camera" 400x225.
	DataRef gs(obs_data_create()), cs(obs_data_create());
	const char *kind = kTestPatternId;
	if (!o.window.empty()) {
		kind = "window_capture";
		obs_data_set_string(gs.get(), "window", o.window.c_str());
		obs_data_set_int(gs.get(), "method", 2); // Windows Graphics Capture
	} else if (!o.media.empty()) {
		kind = "ffmpeg_source";
		obs_data_set_string(gs.get(), "local_file", getup::toUtf8(o.media).c_str());
		obs_data_set_bool(gs.get(), "looping", true);
	}
	obs_data_set_int(cs.get(), "width", 400);
	obs_data_set_int(cs.get(), "height", 225);
	obs_data_set_int(cs.get(), "color", 0xFF00FF00); // green
	SourceRef game(obs_source_create_private(kind, "game", gs.get())), camera(obs_source_create_private("color_source_v3", "camera", cs.get())),
		tone(obs_source_create_private(kTestToneId, "tone", nullptr));
	SceneRef wide(obs_scene_create_private("getup horizontal scene"));
	EncoderRef audio(obs_audio_encoder_create("ffmpeg_aac", "getup dual audio", encoderSettings(o.videoEncoder, "ffmpeg_aac", 6000, 160, nullptr).audio.get(), 0, nullptr));
	if (!check(game && camera && tone && wide && audio, "the sources and the encoder of the sound"))
		return 2;
	obs_encoder_set_audio(audio.get(), obs_get_audio());
	place(wide.get(), game.get(), 0, 0, 1);
	place(wide.get(), camera.get(), 1400, 830, 1);
	place(wide.get(), tone.get(), 0, 0, 1);
	obs_set_output_source(0, obs_scene_get_source(wide.get()));
	struct Off {
		~Off() { obs_set_output_source(0, nullptr); }
	} off;

	Vertical tall;
	obs_sceneitem_t *cameraTall = nullptr;
	auto openTall = [&] { // the middle of the game above, the camera across below
		if (!tall.open())
			return false;
		place(tall.scene.get(), game.get(), 0, 0, 1, o.window.empty() ? 420 : 0);
		cameraTall = place(tall.scene.get(), camera.get(), 0, 1100, 2.7f);
		place(tall.scene.get(), tone.get(), 0, 0, 1);
		return true;
	};
	auto tallVideo = [&] { return obs_canvas_get_video(tall.canvas.get()); };
	Take horizontal, vertical;

	if (o.costSeconds > 0) {
		auto phase = [&](const char *name) {
			pump(2000);
			const auto load = engine.load();
			const uint32_t tallSkipped = tall.canvas ? video_output_get_skipped_frames(tallVideo()) : 0;
			const double cpu = cpuSeconds();
			std::printf("PHASE %s\n", name);
			pump(o.costSeconds * 1000);
			const auto now = engine.load();
			PROCESS_MEMORY_COUNTERS_EX mem{};
			GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&mem), sizeof mem);
			std::printf("COST %s: %.2f cores, %.2f ms per frame, %u frames, %u late, %u skipped, %u of them in vertical, %zu MB\n", name, (cpuSeconds() - cpu) / o.costSeconds,
				    now.frameMs, now.frames - load.frames, now.late - load.late, now.skipped - load.skipped,
				    tall.canvas ? video_output_get_skipped_frames(tallVideo()) - tallSkipped : 0, mem.PrivateUsage >> 20);
		};
		check(horizontal.start(o.folder / "cost-horizontal.mkv", obs_get_video(), o.videoEncoder, audio.get()), "the horizontal recording starts");
		phase("horizontal");
		check(openTall(), "the vertical canvas opens while the horizontal one is recorded");
		phase("idle-vertical");
		check(vertical.start(o.folder / "cost-vertical.mkv", tallVideo(), o.videoEncoder, audio.get()), "the vertical recording starts");
		phase("both");
		check(vertical.stop() && horizontal.stop(), "both files are finished");
		return failed ? 2 : 0;
	}

	if (!check(openTall(), "the vertical canvas opens"))
		return 2;
	for (int i = 0; i < 100 && obs_source_get_width(game.get()) == 0; ++i)
		pump(50);
	check(obs_source_get_width(game.get()) > 0, "the shared source has a picture");
	pump(3000); // the engine is still starting its helpers: 8 of 44 recordings repeated frames in their first 0.6 s without this, 0 of 26 with it
	if (!check(horizontal.start(o.folder / "horizontal.mkv", obs_get_video(), o.videoEncoder, audio.get()) &&
			   vertical.start(o.folder / "vertical.mkv", tallVideo(), o.videoEncoder, audio.get()), "both recordings start"))
		return 2;
	const auto began = std::chrono::steady_clock::now(); // not before: QuickSync takes 1.5 s to open
	auto until = [&](int ms) { pump(ms - int(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - began).count())); };
	until(2000);
	obs_sceneitem_set_visible(cameraTall, false); // only in the vertical one
	until(4000);
	obs_sceneitem_set_visible(cameraTall, true);
	setColor(camera.get(), 0xFFFF00FF); // magenta, in both: it is the same source
	check(engine.resetVideo(1280, 720, 30, 1).code == "video_active", "the picture size cannot change while they record");
	until(6000);
	check(vertical.stop(), "the vertical file is finished");
	check(horizontal.running(), "and the horizontal one goes on");
	check(engine.resetVideo(1280, 720, 30, 1).code == "video_active", "which is enough to keep the picture size");
	until(8000);
	check(horizontal.stop(), "the horizontal file is finished");

	// A reset keeps the old frame rate in the other canvases, so ours is made again.
	tall.close();
	check(engine.resetVideo(1920, 1080, 30, 1).code.empty() && openTall(), "another frame rate, with a new vertical canvas");
	check(vertical.start(o.folder / "vertical-30fps.mkv", tallVideo(), o.videoEncoder, audio.get()), "it is recorded alone");
	pump(2000);
	check(vertical.stop(), "and its file is finished");
	return failed ? 2 : 0;
}
