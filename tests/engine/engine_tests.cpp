// P01-06 failure-path tests against the real libobs runtime (no mocks).
// Exit 0 = all pass, 1 = a check failed, 77 = no usable D3D11 adapter (ctest SKIP).
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "ObsRuntime.h"
#include "Recording.h"
#include "TestSources.h"

#include <util/base.h>
#include <util/bmem.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <future>
#include <string>
#include <thread>

using namespace getup::obs;
namespace fs = std::filesystem;

namespace {

int g_failed = 0;

#define CHECK(cond, ...)                                                      \
	do {                                                                  \
		if (!(cond)) {                                                \
			++g_failed;                                           \
			std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); \
			std::printf("     " __VA_ARGS__);                       \
			std::printf("\n");                                    \
		}                                                             \
	} while (0)

fs::path stageRoot()
{
	wchar_t buf[MAX_PATH * 4];
	GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(sizeof buf / sizeof buf[0]));
	return fs::path(buf).parent_path().parent_path().parent_path();
}

struct TempDir {
	fs::path path;
	TempDir() : path(fs::temp_directory_path() / ("getup-engine-test-" + std::to_string(GetCurrentProcessId())))
	{
		fs::remove_all(path);
		fs::create_directories(path);
	}
	~TempDir() { std::error_code ec; fs::remove_all(path, ec); }
};

bool anyLogContains(const ObsRuntime &rt, const std::string &needle)
{
	for (const auto &l : rt.logLines())
		if (l.find(needle) != std::string::npos)
			return true;
	return false;
}

} // namespace

int main()
{
	RuntimeConfig base;
	base.stageRoot = stageRoot();
	TempDir tmp;

	// --- startup failures: no crash, structured error, engine usable again afterwards ---
	{
		RuntimeConfig bad = base;
		bad.stageRoot = tmp.path / "no-such-stage";
		auto r = ObsRuntime::create(bad);
		CHECK(!r && r.error.code == "runtime_missing", "got '%s'", r.error.code.c_str());
	}
	{
		RuntimeConfig bad = base;
		bad.width = 0;
		auto r = ObsRuntime::create(bad);
		CHECK(!r && r.error.code == "config_invalid", "got '%s'", r.error.code.c_str());
	}
	{
		RuntimeConfig bad = base;
		bad.requiredModules.push_back("no-such-required-module");
		auto r = ObsRuntime::create(bad);
		CHECK(!r && r.error.code == "module_missing", "got '%s'", r.error.code.c_str());
		// Failure after obs_startup/video/audio: everything must have been shut down again.
		CHECK(liveTestSources() == 0, "fixtures alive after failed startup");
	}

	// --- healthy runtime: optional module missing is reported, not fatal ---
	RuntimeConfig cfg = base;
	cfg.extraOptionalModules = {"no-such-optional-module"};
	const long before = bnum_allocs();
	auto created = ObsRuntime::create(cfg);
	if (!created && created.error.code == "graphics_unsupported") {
		std::printf("SKIP: %s\n", created.error.message.c_str());
		return 77;
	}
	CHECK(static_cast<bool>(created), "create failed: %s: %s", created.error.code.c_str(), created.error.message.c_str());
	if (!created)
		return 1;
	ObsRuntime &rt = **created.value;
	bool sawOptional = false, x264 = false;
	for (const auto &m : rt.modules()) {
		if (m.name == "no-such-optional-module")
			sawOptional = !m.loaded && !m.required && m.detail == "not staged";
		if (m.name == "obs-x264")
			x264 = m.loaded && m.required;
	}
	CHECK(sawOptional, "optional missing module not reported correctly");
	CHECK(x264, "obs-x264 not loaded");
	CHECK(rt.capabilitiesJson().find("\"obs_x264\"") != std::string::npos, "x264 encoder missing from capabilities");

	// --- sanitized logs: secrets written through libobs's logger never reach our sink ---
	blog(LOG_INFO, "probe key=SENTINEL_KEY_12345 url=rtmp://live.example.com/app/SENTINEL_STREAMKEY_67890");
	CHECK(!anyLogContains(rt, "SENTINEL_KEY_12345") && !anyLogContains(rt, "SENTINEL_STREAMKEY_67890"), "secret leaked into log");
	CHECK(anyLogContains(rt, "<redacted>"), "redaction marker absent (log sink not wired?)");

	// --- recording failure cases ---
	RecordingRequest req;
	req.durationSeconds = 1;

	req.outputPath = tmp.path / "missing-dir" / "x.mkv"; // invalid output location
	auto r1 = recordFixture(rt, req);
	CHECK(!r1.ok && r1.error.code == "invalid_output_path", "got '%s'", r1.error.code.c_str());

	req.outputPath = tmp.path / "exists.mkv"; // existing file must not be overwritten
	{ std::ofstream(req.outputPath, std::ios::binary) << "keep"; }
	auto r2 = recordFixture(rt, req);
	CHECK(!r2.ok && r2.error.code == "output_exists", "got '%s'", r2.error.code.c_str());
	CHECK(fs::file_size(req.outputPath) == 4, "existing file was modified");

	req.outputPath = tmp.path / "enc.mkv"; // unsupported encoder ids
	req.videoEncoderId = "no_such_video_encoder";
	auto r3 = recordFixture(rt, req);
	CHECK(!r3.ok && r3.error.code == "encoder_unsupported" && !fs::exists(req.outputPath), "got '%s'", r3.error.code.c_str());
	req.videoEncoderId = "obs_x264";
	req.audioEncoderId = "no_such_audio_encoder";
	auto r4 = recordFixture(rt, req);
	CHECK(!r4.ok && r4.error.code == "encoder_unsupported", "got '%s'", r4.error.code.c_str());
	req.audioEncoderId = "ffmpeg_aac";

	req.videoEncoderId = "ffmpeg_aac"; // registered, but an audio encoder used as the video encoder
	auto r5 = recordFixture(rt, req);
	CHECK(!r5.ok, "audio encoder accepted as video encoder");
	req.videoEncoderId = "obs_x264";

	req.durationSeconds = 0; // invalid duration
	auto r6 = recordFixture(rt, req);
	CHECK(!r6.ok && r6.error.code == "config_invalid", "got '%s'", r6.error.code.c_str());
	req.durationSeconds = 1;

	// calls from the wrong thread are refused, not executed
	auto r7 = std::async(std::launch::async, [&] { return recordFixture(rt, req); }).get();
	CHECK(!r7.ok && r7.error.code == "wrong_thread", "got '%s'", r7.error.code.c_str());

	// engine still healthy after every failure: a real recording succeeds
	req.outputPath = tmp.path / "ok.mkv";
	auto ok = recordFixture(rt, req);
	CHECK(ok.ok && ok.stopCode == 0 && ok.totalFrames > 30, "recording after failures: %s: %s", ok.error.code.c_str(), ok.error.message.c_str());
	CHECK(fs::exists(req.outputPath) && fs::file_size(req.outputPath) > 10000, "output missing or tiny");

	// clean shutdown, then libobs logging must not call into the destroyed sink
	created.value->reset();
	CHECK(liveTestSources() == 0, "fixtures alive after shutdown");
	// win-capture waits for its start-up thread only the first time a process loads it (wait_for_hook_initialization), and this is the
	// second: the thread may hold its blocks a moment longer. A real leak never goes away.
	for (int i = 0; i < 100 && bnum_allocs() != before; ++i)
		std::this_thread::sleep_for(std::chrono::milliseconds(100));
	CHECK(bnum_allocs() == before, "leaks=%ld, %d at shutdown", bnum_allocs() - before, ObsRuntime::lastShutdownLeakCount());
	blog(LOG_INFO, "after shutdown: handler must be restored");

	std::printf(g_failed ? "engine_tests: %d FAILED\n" : "engine_tests: all passed\n", g_failed);
	return g_failed ? 1 : 0;
}
