// getup_engine_probe: console proof of the real media engine (P01).
//   --capabilities [--out <json>]           start the engine, write the capability report
//   --record-fixture <file.mkv>             record the synthetic pattern+tone fixture
//       [--duration-seconds N] [--adapter N] [--cycles N]
//   --switch                                with --record-fixture: record a Studio session instead (P02-05):
//                                           red -> blue cut, source added + deleted while recording, back to red
//   --fade                                  with --record-fixture: E6 transitions (6 s): red -> blue fade 1 s at 2 s, type changed
//                                           to swipe while on air at 3.5 s, swipe back to red at 4 s (verify-fade.py)
//   --capture-matrix <out.json> [--media f] [--include-camera] [--exe <game.exe>]   one real instance per source class, PASS/SKIP/FAIL
//   --record-capture <file.mkv> --kind display|window|game|video_device|address [--exe <program.exe> | --media srt://...] [--duration-seconds N]   one source, recorded
//   --record-audio <file.mkv> --audio-mode tone|devices|app [--seconds N] [--mic <device id|default|program.exe>] [--report f.json]   E2: Recorder + AudioMixer
//   --stream <rtmp(s) url> --key K [--seconds N] [--delay S] [--expect-reconnect | --expect-error TEXT [--retries N] | --stop-in connecting|reconnecting] [--sessions N] [--trust-ca f.der] [--service TikTok] [--report f.json]   E3: Streamer + AudioMixer to a (local) server
//   --streams <url>,<url>[,<url>,<url>] --key K [--second-kbps N] [--video-encoder ID]   P05-02: several servers at once, shared encoders
//   --dual-canvas <folder> [--video-encoder ID] [--window title:class:exe | --media f] [--cost-seconds N]   P08: a horizontal and a vertical canvas at once (verify-dual.py)
//   --remux <folder> [--cancel-at PERCENT] [--quit-at PERCENT] [--reserve-mb N]   P03-05: every .mkv of the folder to MP4, one JSON line per job (no engine)
//   --stage <root>                          runtime root (default: two levels above this exe)
// Exit codes: 0 ok, 1 usage, 2 engine/recording failure, 77 graphics unsupported (ctest SKIP).
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dbghelp.h>
#include <psapi.h>

#include "AudioProbe.h"
#include "DualCanvas.h"
#include "CaptureMatrix.h"
#include "ObsRuntime.h"
#include "Recording.h"
#include "Audio.h"
#include "Recorder.h"
#include "Remux.h"
#include "ReplayBuffer.h"
#include "SourceCatalog.h"
#include "StreamProbe.h"
#include "Studio.h"
#include "TestSources.h"
#include "VirtualCam.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <chrono>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

using namespace getup::obs;
namespace fs = std::filesystem;

namespace {

int usage()
{
	std::fputs("usage: getup_engine_probe [--stage <root>] (--capabilities [--out f.json] | "
		   "--record-fixture f.mkv [--duration-seconds N] [--adapter N] [--cycles N])\n",
		   stderr);
	return 1;
}

fs::path defaultStage()
{
	wchar_t buf[MAX_PATH * 4];
	const DWORD n = GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(sizeof buf / sizeof buf[0]));
	if (n == 0 || n >= sizeof buf / sizeof buf[0])
		return {};
	return fs::path(buf).parent_path().parent_path().parent_path(); // <stage>/bin/64bit/<exe>
}


// Probe-only crash diagnostics: print a symbolized stack so engine faults are never silent.
LONG WINAPI crashFilter(EXCEPTION_POINTERS *ep)
{
	std::fprintf(stderr, "engine_probe: CRASH code=0x%08lx at %p\n", ep->ExceptionRecord->ExceptionCode, ep->ExceptionRecord->ExceptionAddress);
	HANDLE proc = GetCurrentProcess();
	SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME);
	SymInitialize(proc, nullptr, TRUE); // search path from _NT_SYMBOL_PATH and the exe folder
	void *frames[48];
	const USHORT n = CaptureStackBackTrace(0, 48, frames, nullptr);
	alignas(SYMBOL_INFO) char buf[sizeof(SYMBOL_INFO) + 256];
	auto *sym = reinterpret_cast<SYMBOL_INFO *>(buf);
	for (USHORT i = 0; i < n; ++i) {
		sym->SizeOfStruct = sizeof(SYMBOL_INFO);
		sym->MaxNameLen = 255;
		DWORD64 disp = 0;
		HMODULE mod = nullptr;
		char modName[MAX_PATH] = "?";
		if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
				       static_cast<LPCSTR>(frames[i]), &mod))
			GetModuleFileNameA(mod, modName, MAX_PATH);
		const char *base = std::strrchr(modName, '\\');
		if (mod)
			SymLoadModuleEx(proc, nullptr, modName, nullptr, reinterpret_cast<DWORD64>(mod), 0, nullptr, 0); // no-op if loaded
		IMAGEHLP_MODULE64 mi{};
		mi.SizeOfStruct = sizeof mi;
		const bool haveMod = SymGetModuleInfo64(proc, reinterpret_cast<DWORD64>(frames[i]), &mi);
		std::fprintf(stderr, "  #%u [symtype=%d err=%lu] %s+0x%llx %s\n", i, haveMod ? static_cast<int>(mi.SymType) : -1, GetLastError(), base ? base + 1 : modName,
			     static_cast<unsigned long long>(reinterpret_cast<DWORD64>(frames[i]) - reinterpret_cast<DWORD64>(mod)),
			     SymFromAddr(proc, reinterpret_cast<DWORD64>(frames[i]), &disp, sym) ? sym->Name : "");
	}
	return EXCEPTION_EXECUTE_HANDLER;
}

size_t workingSetKb()
{
	PROCESS_MEMORY_COUNTERS pmc{};
	return GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof pmc) ? pmc.WorkingSetSize / 1024 : 0;
}

fs::path cyclePath(const fs::path &base, int cycle, int cycles)
{
	if (cycles == 1)
		return base;
	return base.parent_path() / (base.stem().string() + "_c" + std::to_string(cycle) + base.extension().string());
}


// P02-05 evidence scenario (7 s): all timing is wall clock, checked from the file by verify-switch.py.
//   0-2 s Red  | 2 s cut to Blue | 3 s add a green square to Blue | 4 s delete that source while on program | 5 s cut to Red
// The 440 Hz tone is one source shared by both scenes, so audio must continue across the cuts.
RecordingResult recordSwitchSession(ObsRuntime &engine, const fs::path &path)
{
	Studio studio(engine);
	RecordingResult fail;
	auto bad = [&](const char *what, const Error &e) {
		fail.error = {e.code.empty() ? "scenario_failed" : e.code, std::string(what) + ": " + e.message, {}};
		return fail;
	};
	auto red = studio.createSource("color_source_v3", "Red", R"({"color":4278190335,"width":1920,"height":1080})");
	auto blue = studio.createSource("color_source_v3", "Blue", R"({"color":4294901760,"width":1920,"height":1080})"); // ABGR
	auto tone = studio.createSource(kTestToneId, "Tone");
	auto sa = studio.createScene("Red scene"), sb = studio.createScene("Blue scene");
	if (!red || !blue || !tone || !sa || !sb)
		return bad("setup", red ? (blue ? (tone ? sa.error : tone.error) : blue.error) : red.error);
	studio.addItem(*sa.value, *red.value);
	studio.addItem(*sa.value, *tone.value);
	studio.addItem(*sb.value, *blue.value);
	studio.addItem(*sb.value, *tone.value);
	if (auto st = studio.setProgramScene(*sa.value); !st.ok())
		return bad("program", st.error);

	RecordingRequest req;
	req.outputPath = path;
	req.durationSeconds = 7;
	req.useFixtureScene = false;
	Error scenarioError;
	req.whileRecording = [&] {
		using namespace std::chrono;
		const auto t0 = steady_clock::now();
		auto at = [&](int ms) { std::this_thread::sleep_until(t0 + milliseconds(ms)); };
		Id green, greenItem;
		at(2000);
		if (auto st = studio.setProgramScene(*sb.value); !st.ok()) scenarioError = st.error;
		at(3000);
		auto g = studio.createSource("color_source_v3", "Green", R"({"color":4278255360,"width":400,"height":400})");
		if (g) {
			green = *g.value;
			auto gi = studio.addItem(*sb.value, green);
			if (gi) {
				greenItem = *gi.value;
				ItemTransform t;
				t.posX = 200; t.posY = 200;
				studio.setTransform(greenItem, t);
			}
		}
		at(4000);
		if (!green.empty()) studio.deleteSource(green);
		at(5000);
		if (auto st = studio.setProgramScene(*sa.value); !st.ok()) scenarioError = st.error;
	};
	RecordingResult r = recordFixture(engine, req);
	if (r.ok && !scenarioError.code.empty())
		return bad("scenario", scenarioError);
	return r;
}

// E6 evidence scenario (6 s), checked by verify-fade.py.
//   0-2 s Red | 2 s fade (1000 ms) to Blue | 3.5 s transition type -> swipe (600 ms), on air | 4 s swipe to Red | 6 s end
RecordingResult recordFadeSession(ObsRuntime &engine, const fs::path &path)
{
	Studio studio(engine);
	RecordingResult fail;
	auto bad = [&](const char *what, const Error &e) {
		fail.error = {e.code.empty() ? "scenario_failed" : e.code, std::string(what) + ": " + e.message, {}};
		return fail;
	};
	auto red = studio.createSource("color_source_v3", "Red", R"({"color":4278190335,"width":1920,"height":1080})");
	auto blue = studio.createSource("color_source_v3", "Blue", R"({"color":4294901760,"width":1920,"height":1080})"); // ABGR
	auto tone = studio.createSource(kTestToneId, "Tone");
	auto sa = studio.createScene("Red scene"), sb = studio.createScene("Blue scene");
	if (!red || !blue || !tone || !sa || !sb)
		return bad("setup", red ? (blue ? (tone ? sa.error : tone.error) : blue.error) : red.error);
	studio.addItem(*sa.value, *red.value);
	studio.addItem(*sa.value, *tone.value);
	studio.addItem(*sb.value, *blue.value);
	studio.addItem(*sb.value, *tone.value);
	if (auto st = studio.setTransition("fade_transition", 1000); !st.ok())
		return bad("transition", st.error);
	if (auto st = studio.setProgramScene(*sa.value); !st.ok())
		return bad("program", st.error);

	RecordingRequest req;
	req.outputPath = path;
	req.durationSeconds = 6;
	req.useFixtureScene = false;
	Error scenarioError;
	req.whileRecording = [&] {
		using namespace std::chrono;
		const auto t0 = steady_clock::now();
		auto at = [&](int ms) { std::this_thread::sleep_until(t0 + milliseconds(ms)); };
		at(2000);
		if (auto st = studio.setProgramScene(*sb.value); !st.ok()) scenarioError = st.error;
		at(3500);
		if (auto st = studio.setTransition("swipe_transition", 600); !st.ok()) scenarioError = st.error;
		at(4000);
		if (auto st = studio.setProgramScene(*sa.value); !st.ok()) scenarioError = st.error;
	};
	RecordingResult r = recordFixture(engine, req);
	if (r.ok && !scenarioError.code.empty())
		return bad("scenario", scenarioError);
	return r;
}

// E6 evidence scenario (6 s), checked by verify-filters.py: a video filter (saturation -1 = greyscale) on the red source and an
// audio filter (gain -20 dB) on the tone, both added at 2 s with settings, switched off at 4 s.
RecordingResult recordFilterSession(ObsRuntime &engine, const fs::path &path)
{
	Studio studio(engine);
	RecordingResult fail;
	auto bad = [&](const char *what, const Error &e) {
		fail.error = {e.code.empty() ? "scenario_failed" : e.code, std::string(what) + ": " + e.message, {}};
		return fail;
	};
	auto red = studio.createSource("color_source_v3", "Red", R"({"color":4278190335,"width":1920,"height":1080})");
	auto tone = studio.createSource(kTestToneId, "Tone");
	auto scene = studio.createScene("Filters");
	if (!red || !tone || !scene)
		return bad("setup", red ? (tone ? scene.error : tone.error) : red.error);
	studio.addItem(*scene.value, *red.value);
	studio.addItem(*scene.value, *tone.value);
	if (auto st = studio.setProgramScene(*scene.value); !st.ok())
		return bad("program", st.error);

	RecordingRequest req;
	req.outputPath = path;
	req.durationSeconds = 6;
	req.useFixtureScene = false;
	Error scenarioError;
	req.whileRecording = [&] {
		using namespace std::chrono;
		const auto t0 = steady_clock::now();
		auto at = [&](int ms) { std::this_thread::sleep_until(t0 + milliseconds(ms)); };
		auto fail = [&](const Error &e) { if (scenarioError.code.empty()) scenarioError = e; };
		at(2000);
		auto vf = studio.addFilter(*red.value, "color_filter_v2", "Grey");
		auto af = studio.addFilter(*tone.value, "gain_filter", "Quieter");
		if (!vf || !af)
			return fail(vf ? af.error : vf.error);
		if (auto st = setProperty(studio, *vf.value, "saturation", "-1"); !st.ok()) fail(st.error);
		if (auto st = setProperty(studio, *af.value, "db", "-20"); !st.ok()) fail(st.error);
		at(4000);
		if (auto st = studio.setFilterEnabled(*vf.value, false); !st.ok()) fail(st.error);
		if (auto st = studio.setFilterEnabled(*af.value, false); !st.ok()) fail(st.error);
	};
	RecordingResult r = recordFixture(engine, req);
	if (r.ok && !scenarioError.code.empty())
		return bad("scenario", scenarioError);
	return r;
}

// E7 / P03-06 evidence scenario (~25 s), checked by verify-replay.py. Replay buffer of 5 s on a program that is red for 4 s and then
// blue, and carries a 440 Hz tone, while a recording runs: save at 11 s, at 12.5 s and at 14 s followed at once by a stop. All three
// names collide on purpose. Then a buffer whose folder is taken away: the save must be reported as failed and the next one must work.
// `dir` receives the files (it is emptied by the ctest fixture) and clips.txt, the lengths ReplayBuffer reported.
RecordingResult recordReplaySession(ObsRuntime &engine, const fs::path &dir)
{
	Studio studio(engine);
	RecordingResult fail;
	auto bad = [&](const char *what, const Error &e) {
		fail.error = {e.code.empty() ? "scenario_failed" : e.code, std::string(what) + ": " + e.message, {}};
		return fail;
	};
	auto red = studio.createSource("color_source_v3", "Red", R"({"color":4278190335,"width":1920,"height":1080})");
	auto blue = studio.createSource("color_source_v3", "Blue", R"({"color":4294901760,"width":1920,"height":1080})");
	auto tone = studio.createSource(kTestToneId, "Tone");
	auto sa = studio.createScene("A"), sb = studio.createScene("B");
	if (!red || !blue || !tone || !sa || !sb)
		return bad("setup", red ? (blue ? (tone ? sa.error : tone.error) : blue.error) : red.error);
	studio.addItem(*sa.value, *red.value);
	studio.addItem(*sa.value, *tone.value);
	studio.addItem(*sb.value, *blue.value);
	studio.addItem(*sb.value, *tone.value);
	if (auto st = studio.setProgramScene(*sa.value); !st.ok())
		return bad("program", st.error);
	std::error_code ec;
	fs::create_directories(dir, ec);

	ReplayBuffer rb(engine);
	ReplayConfig cfg;
	cfg.directory = dir;
	cfg.filenameFormat = "Replay 100%% test"; // no time in it: every save has the same name
	cfg.seconds = 5;
	{
		ReplayConfig wrong = cfg;
		wrong.filenameFormat = std::string(230, 'x');
		if (rb.start(wrong).error.code != "config_invalid")
			return bad("name", {"scenario_failed", "a name that libobs would cut was accepted", {}});
		wrong = cfg;
		wrong.seconds = 1200;
		wrong.videoBitrateKbps = 100000;
		MEMORYSTATUSEX mem{sizeof(MEMORYSTATUSEX)};
		if (GlobalMemoryStatusEx(&mem) && mem.ullAvailPhys / 1048576 < 30000 && rb.start(wrong).error.code != "memory")
			return bad("memory", {"scenario_failed", "a buffer larger than half of the free memory was accepted", {}});
	}
	Recorder rec(engine);
	RecorderConfig rc;
	rc.directory = dir;
	rc.filenameFormat = "peer";
	if (auto st = rec.start(rc); !st.ok())
		return bad("recording", st.error);
	if (auto st = rb.start(cfg); !st.ok())
		return bad("start", st.error);
	std::ofstream clips(dir / "clips.txt");
	auto note = [&] { const ReplayInfo i = rb.info(); clips << i.lastSaved.filename().string() << '\t' << i.lastSeconds << '\n'; };
	using namespace std::chrono;
	const auto t0 = steady_clock::now();
	auto at = [&](int ms) { std::this_thread::sleep_until(t0 + milliseconds(ms)); };
	auto waitSaved = [&](int n) {
		for (int i = 0; i < 200 && rb.info().saved < n; ++i)
			std::this_thread::sleep_for(milliseconds(50));
		return rb.info().saved >= n;
	};
	at(4000);
	if (auto st = studio.setProgramScene(*sb.value); !st.ok())
		return bad("program", st.error);
	at(11000);
	if (auto st = rb.save(); !st.ok())
		return bad("save 1", st.error);
	if (rb.save().error.code != "save_in_progress")
		return bad("save", {"scenario_failed", "a second save while muxing was not refused", {}});
	if (!waitSaved(1))
		return bad("save 1", {"scenario_failed", "the first replay was never reported as saved", {}});
	note();
	at(12500);
	if (auto st = rb.save(); !st.ok())
		return bad("save 2", st.error);
	if (!waitSaved(2))
		return bad("save 2", {"scenario_failed", "the second replay was never reported as saved", {}});
	note();
	at(14000);
	if (auto st = rb.save(); !st.ok())
		return bad("save 3", st.error);
	if (auto st = rb.stop(); !st.ok())
		return bad("stop", st.error);
	if (rb.save().error.code != "not_buffering")
		return bad("stop", {"scenario_failed", "a save after stop was not refused", {}});
	for (int i = 0; i < 200 && rb.info().state != ReplayState::Idle; ++i)
		std::this_thread::sleep_for(milliseconds(50));
	const ReplayInfo info = rb.info();
	std::printf("replay: saved=%d last=%s\n", info.saved, info.lastSaved.string().c_str());
	if (info.state != ReplayState::Idle || info.saved != 3 || info.failed != 0 || !info.lastError.empty())
		return bad("stop", {"scenario_failed", "stopping right after a save lost it, or did not end cleanly", {}});
	note();
	at(16000);
	if (auto st = rec.stop(); !st.ok())
		return bad("recording", st.error);
	for (int i = 0; i < 200 && rec.active(); ++i)
		std::this_thread::sleep_for(milliseconds(50));
	if (rec.active() || !rec.info().lastError.empty())
		return bad("recording", {"scenario_failed", "the recording that ran next to the buffer did not end cleanly", {}});

	cfg.directory = dir / "gone";
	fs::create_directories(cfg.directory, ec);
	if (auto st = rb.start(cfg); !st.ok())
		return bad("start again", st.error);
	std::this_thread::sleep_for(milliseconds(2500));
	fs::remove(cfg.directory, ec);
	std::ofstream(cfg.directory) << "in the way";
	if (auto st = rb.save(); !st.ok())
		return bad("save without a folder", st.error);
	const auto t1 = steady_clock::now();
	while (rb.info().saving && steady_clock::now() - t1 < seconds(40)) // the muxer crashes, and Windows took up to 12 s to write its report
		std::this_thread::sleep_for(milliseconds(50));
	const ReplayInfo lost = rb.info();
	std::printf("replay without a folder: failed=%d after %.1f s: %s\n", lost.failed, duration<double>(steady_clock::now() - t1).count(), lost.saveError.c_str());
	if (lost.saving || lost.failed != 1 || lost.saved != 0 || lost.saveError.empty() || lost.state != ReplayState::Idle || lost.lastError != lost.saveError)
		return bad("save without a folder", {"scenario_failed", "a replay that was never written was not reported as failed", {}});
	fs::remove(cfg.directory, ec);
	fs::create_directories(cfg.directory, ec);
	if (auto st = rb.start(cfg); !st.ok())
		return bad("start after a failure", st.error);
	std::this_thread::sleep_for(milliseconds(2500));
	if (auto st = rb.save(); !st.ok())
		return bad("save after a failure", st.error);
	rb.close(); // what closing the app does: the save still finishes
	const ReplayInfo closed = rb.info();
	fail.ok = closed.state == ReplayState::Idle && closed.saved == 1 && closed.failed == 0;
	fail.totalFrames = info.saved + closed.saved;
	// The check behind every "saved": a file cut in half and a file that is no media are both refused.
	const fs::path half = dir / "half.bin";
	fs::copy_file(closed.lastSaved, half, ec);
	fs::resize_file(half, fs::file_size(closed.lastSaved, ec) / 2, ec);
	if (!playableSeconds(closed.lastSaved) || playableSeconds(half) || playableSeconds(dir / "clips.txt"))
		return bad("check", {"scenario_failed", "a damaged file passed as a replay, or a good one did not", {}});
	if (!fail.ok)
		fail.error = {"scenario_failed", "the save after a failure, or closing during it, lost the replay", {}};
	return fail;
}

// E8 evidence scenario (~6 s), checked by verify-tracks.py: two tone strips, A (0 dB) only on track 1 and B (-20 dB) only on track 2,
// recorded as a two-track file in the container named by `container`.
RecordingResult recordTracksSession(ObsRuntime &engine, const fs::path &path, const std::string &container)
{
	Studio studio(engine);
	RecordingResult fail;
	auto bad = [&](const char *what, const Error &e) {
		fail.error = {e.code.empty() ? "scenario_failed" : e.code, std::string(what) + ": " + e.message, {}};
		return fail;
	};
	auto red = studio.createSource("color_source_v3", "Red", R"({"color":4278190335,"width":1920,"height":1080})");
	auto scene = studio.createScene("Tracks");
	if (!red || !scene)
		return bad("setup", red ? scene.error : red.error);
	studio.addItem(*scene.value, *red.value);
	if (auto st = studio.setProgramScene(*scene.value); !st.ok())
		return bad("program", st.error);
	AudioMixer mixer(engine);
	struct Strip { const char *key; int channel; int tracks; float db; };
	for (const Strip &sp : {Strip{"a", 1, 1, 0.0f}, Strip{"b", 2, 2, -20.0f}}) {
		if (Status st = mixer.addStrip({sp.key, sp.key, kTestToneId, sp.channel}); !st.ok()) return bad("strip", st.error);
		if (Status st = mixer.setTracks(sp.key, sp.tracks); !st.ok()) return bad("tracks", st.error);
		if (Status st = mixer.setVolumeDb(sp.key, sp.db); !st.ok()) return bad("volume", st.error);
		if (Status st = mixer.setDevice(sp.key, "on"); !st.ok()) return bad("device", st.error);
	}
	Recorder rec(engine);
	RecorderConfig cfg;
	cfg.directory = path.parent_path();
	cfg.filenameFormat = path.stem().string();
	cfg.container = container;
	cfg.tracks = 3;
	if (Status st = rec.start(cfg); !st.ok())
		return bad("start", st.error);
	for (int i = 0; i < 200 && rec.info().state != RecorderState::Recording; ++i)
		std::this_thread::sleep_for(std::chrono::milliseconds(50));
	std::this_thread::sleep_for(std::chrono::seconds(5));
	rec.stop();
	for (int i = 0; i < 400 && rec.info().state != RecorderState::Idle; ++i)
		std::this_thread::sleep_for(std::chrono::milliseconds(50));
	const RecorderInfo info = rec.info();
	std::printf("tracks: file=%s frames=%d\n", info.path.string().c_str(), info.frames);
	fail.ok = info.state == RecorderState::Idle && info.stopCode == 0 && info.frames > 0 && info.lastError.empty();
	fail.totalFrames = info.frames;
	if (!fail.ok)
		fail.error = {"scenario_failed", "the recording did not finish cleanly: " + info.lastError, {}};
	return fail;
}

// E8 evidence: the virtual camera output publishes the on-air frame into its shared-memory queue (read back here the way the DirectShow
// filter reads it): state READY, canvas size, NV12 centre pixel of a red scene. Exit code 0 = all checks passed.
int runVirtualCamProbe(ObsRuntime &engine, int holdSeconds)
{
	Studio studio(engine);
	auto red = studio.createSource("color_source_v3", "Red", R"({"color":4278190335,"width":1920,"height":1080})");
	auto scene = studio.createScene("Cam");
	if (!red || !scene || !studio.addItem(*scene.value, *red.value) || !studio.setProgramScene(*scene.value).ok()) {
		std::fprintf(stderr, "vcam: setup failed\n");
		return 2;
	}
	int failures = 0;
	auto check = [&](bool ok, const char *what) { std::printf("%s %s\n", ok ? "PASS" : "FAIL", what); failures += !ok; };
	std::printf("vcam: DirectShow filter registered on this machine: %s\n", VirtualCam::installed() ? "yes" : "no");
	{
		VirtualCam cam(engine);
		check(cam.stop().error.code == "not_running", "stop without start is refused");
		const Status st = cam.start();
		check(st.ok(), "virtual camera output starts");
		if (!st.ok()) {
			std::fprintf(stderr, "vcam: %s: %s\n", st.error.code.c_str(), st.error.message.c_str());
			return 2;
		}
		check(cam.start().error.code == "already_running", "second start refused");
		VirtualCam second(engine);
		check(second.start().error.code == "output_start_failed", "a second instance cannot take the same camera");
		std::this_thread::sleep_for(std::chrono::milliseconds(1500));
		HANDLE h = OpenFileMappingW(FILE_MAP_READ, FALSE, L"OBSVirtualCamVideo");
		check(h != nullptr, "the shared-memory queue exists");
		if (h) {
			const uint8_t *base = static_cast<const uint8_t *>(MapViewOfFile(h, FILE_MAP_READ, 0, 0, 0));
			struct Header { volatile uint32_t w, r, state; uint32_t offsets[3]; uint32_t type, cx, cy; uint64_t interval; };
			const auto *hd = reinterpret_cast<const Header *>(base);
			check(base && hd->state == 2, "queue state is READY");
			check(base && hd->cx == 1920 && hd->cy == 1080, "queue holds the canvas size");
			if (base && hd->state == 2) {
				bool isRed = false;
				int y = 0, v = 0;
				for (int i = 0; i < 3 && !isRed; ++i) { // the newest of the three slots is the one being written or just written
					const uint8_t *frame = base + hd->offsets[i] + 32;
					y = frame[(hd->cy / 2) * hd->cx + hd->cx / 2];
					const uint8_t *uv = frame + hd->cx * hd->cy;
					v = uv[(hd->cy / 4) * hd->cx + (hd->cx / 2 & ~1) + 1];
					isRed |= y > 50 && y < 80 && v > 200;
				}
				std::printf("vcam: centre NV12 Y=%d V=%d (red is about Y=63, V=240)\n", y, v);
				check(isRed, "the on-air red frame is in the queue");
			}
			if (base) UnmapViewOfFile(base);
			CloseHandle(h);
		}
		if (holdSeconds > 0) { // lets an external consumer (ffmpeg dshow, a browser) look at the camera meanwhile
			std::printf("vcam: holding the camera open for %d s\n", holdSeconds);
			std::this_thread::sleep_for(std::chrono::seconds(holdSeconds));
		}
		check(cam.stop().ok(), "stop accepted");
		bool idle = false;
		for (int i = 0; i < 100 && !idle; ++i) {
			idle = cam.info().state == VirtualCamState::Idle;
			if (!idle) std::this_thread::sleep_for(std::chrono::milliseconds(50));
		}
		check(idle, "virtual camera returns to idle");
		HANDLE gone = OpenFileMappingW(FILE_MAP_READ, FALSE, L"OBSVirtualCamVideo");
		check(gone == nullptr, "the queue is released after stop");
		if (gone) CloseHandle(gone);
		check(cam.start().ok(), "it can be started again");
	}
	return failures ? 1 : 0;
}

// P03-05: folder in, so file names never pass through the ANSI command line. Results are UTF-8 JSON for scripts/verify-remux.py.
int runRemuxProbe(const fs::path &folder, int cancelAt, int quitAt, int reserveMb)
{
	auto utf8 = [](const fs::path &p) { const auto s = p.filename().u8string(); return std::string(s.begin(), s.end()); };
	RemuxQueue queue(uint64_t(reserveMb) * 1024 * 1024);
	for (const auto &e : fs::directory_iterator(folder))
		if (e.path().extension() == L".mkv")
			if (const Status st = queue.add(e.path()); !st.ok())
				std::fprintf(stderr, "add: %s\n", st.error.message.c_str());
	static const char *names[] = {"queued", "working", "done", "failed", "cancelled"};
	int maxWorking = 0;
	for (bool busy = true; busy; std::this_thread::sleep_for(std::chrono::milliseconds(2))) {
		const auto jobs = queue.jobs();
		maxWorking = (std::max)(maxWorking, int(std::count_if(jobs.begin(), jobs.end(), [](const RemuxJob &j) { return j.state == RemuxState::Working; })));
		busy = std::any_of(jobs.begin(), jobs.end(), [](const RemuxJob &j) { return j.state == RemuxState::Queued || j.state == RemuxState::Working; });
		for (const RemuxJob &j : jobs) {
			if (cancelAt >= 0 && j.state == RemuxState::Working && j.percent >= cancelAt)
				queue.cancel(j.id);
			if (quitAt >= 0 && j.percent >= quitAt)
				return 0; // the queue is destroyed mid-job, as when the app closes
		}
	}
	for (const RemuxJob &j : queue.jobs())
		std::printf("{\"source\": \"%s\", \"state\": \"%s\", \"percent\": %d, \"target\": \"%s\", \"note\": \"%s\", \"maxWorking\": %d}\n", utf8(j.source).c_str(),
			    names[int(j.state)], j.percent, utf8(j.target).c_str(), j.note.c_str(), maxWorking);
	return 0;
}

} // namespace

int main(int argc, char **argv)
{
	for (int i = 1; i < argc; ++i)
		if (std::strcmp(argv[i], "--matrix-window-target") == 0)
			return runWindowTarget();
	SetUnhandledExceptionFilter(crashFilter);
	std::setvbuf(stdout, nullptr, _IONBF, 0); // keep progress visible if the engine ever crashes
	std::string out, record;
	fs::path stage;
	bool caps = false, sw = false, fade = false, filters = false, replay = false, camera = false;
	std::string tracksContainer, remux;
	int cancelAt = -1, quitAt = -1, reserveMb = 512;
	bool vcam = false;
	int hold = 0;
	std::string matrix, media, recCap, kind, exe, recAudio, audioMode, mic, reportFile, streamUrl, streamKey;
	bool expectReconnect = false;
	std::string expectError, stopIn, trustCa, service;
	int retries = -1, sessions = 1;
	std::vector<std::string> streamUrls;
	std::string videoEncoder;
	DualOptions dual;
	int secondKbps = 6000;
	int delaySec = 0;
	int seconds = 5;
	int duration = 5, cycles = 1;
	uint32_t adapter = 0;
	for (int i = 1; i < argc; ++i) {
		const std::string a = argv[i];
		std::string v;
		auto next = [&] { return i + 1 < argc && (v = argv[++i], true); };
		if (a == "--capabilities") caps = true;
		else if (a == "--switch") sw = true;
		else if (a == "--fade") fade = true;
		else if (a == "--filters") filters = true;
		else if (a == "--replay") replay = true;
		else if (a == "--vcam") vcam = true;
		else if (a == "--remux" && next()) remux = v;
		else if (a == "--dual-canvas" && next()) dual.folder = v;
		else if (a == "--window" && next()) dual.window = v;
		else if (a == "--cost-seconds" && next()) dual.costSeconds = std::atoi(v.c_str());
		else if (a == "--cancel-at" && next()) cancelAt = std::atoi(v.c_str());
		else if (a == "--quit-at" && next()) quitAt = std::atoi(v.c_str());
		else if (a == "--reserve-mb" && next()) reserveMb = std::atoi(v.c_str());
		else if (a == "--hold" && next()) hold = std::atoi(v.c_str());
		else if (a == "--tracks" && next()) tracksContainer = v;
		else if (a == "--capture-matrix" && next()) matrix = v;
		else if (a == "--media" && next()) media = v;
		else if (a == "--include-camera") camera = true;
		else if (a == "--record-capture" && next()) recCap = v;
		else if (a == "--kind" && next()) kind = v;
		else if (a == "--exe" && next()) exe = v;
		else if (a == "--record-audio" && next()) recAudio = v;
		else if (a == "--audio-mode" && next()) audioMode = v;
		else if (a == "--mic" && next()) mic = v;
		else if (a == "--report" && next()) reportFile = v;
		else if (a == "--stream" && next()) streamUrl = v;
		else if (a == "--streams" && next())
			for (std::stringstream list(v); std::getline(list, v, ',');) streamUrls.push_back(v);
		else if (a == "--second-kbps" && next()) secondKbps = std::atoi(v.c_str());
		else if (a == "--video-encoder" && next()) videoEncoder = v;
		else if (a == "--key" && next()) streamKey = v;
		else if (a == "--delay" && next()) delaySec = std::atoi(v.c_str());
		else if (a == "--expect-reconnect") expectReconnect = true;
		else if (a == "--expect-error" && next()) expectError = v;
		else if (a == "--service" && next()) service = v;
		else if (a == "--trust-ca" && next()) trustCa = v;
		else if (a == "--retries" && next()) retries = std::atoi(v.c_str());
		else if (a == "--stop-in" && next()) stopIn = v;
		else if (a == "--sessions" && next()) sessions = std::atoi(v.c_str());
		else if (a == "--seconds" && next()) seconds = std::atoi(v.c_str());
		else if (a == "--out" && next()) out = v;
		else if (a == "--record-fixture" && next()) record = v;
		else if (a == "--stage" && next()) stage = v;
		else if (a == "--duration-seconds" && next()) duration = std::atoi(v.c_str());
		else if (a == "--cycles" && next()) cycles = std::atoi(v.c_str());
		else if (a == "--adapter" && next()) adapter = static_cast<uint32_t>(std::atoi(v.c_str()));
		else return usage();
	}
	if (!remux.empty())
		return runRemuxProbe(remux, cancelAt, quitAt, reserveMb);
	if (vcam && (caps || !record.empty() || sw || !matrix.empty() || !recCap.empty() || !recAudio.empty() || !streamUrl.empty()))
		return usage();
	const bool doDual = !dual.folder.empty();
	const bool doMatrix = !matrix.empty(), doRecCap = !recCap.empty(), doRecAudio = !recAudio.empty();
	if (!streamUrls.empty()) {
		if (!streamUrl.empty() || !record.empty() || caps || streamKey.empty() || (streamUrls.size() != 2 && streamUrls.size() != 4)) return usage();
	} else if (!streamUrl.empty()) {
		if (doMatrix || doRecCap || doRecAudio || caps || !record.empty() || sw || streamKey.empty() || seconds < 1 || seconds > 600 || delaySec < 0 || delaySec > 900) return usage();
	} else if (doDual) {
		if (caps || !record.empty() || doMatrix || doRecCap || doRecAudio || dual.costSeconds < 0 || dual.costSeconds > 600) return usage();
	} else if (vcam) {
		// validated above
	} else if (doRecAudio) {
		if (doMatrix || doRecCap || caps || !record.empty() || sw || audioMode.empty() || seconds < 1 || seconds > 600) return usage();
	} else if (doRecCap) {
		if (doMatrix || caps || !record.empty() || sw || kind.empty()) return usage();
	} else if (doMatrix ? (caps || !record.empty() || sw || cycles != 1) : (caps == !record.empty() || cycles < 1 || (caps && cycles != 1) || (sw && caps)))
		return usage();
	if (stage.empty()) stage = defaultStage();
	// ObsRuntime::create changes the working directory (libobs data lookup): pin user paths first.
	if (!out.empty()) out = fs::absolute(out).string();
	if (doMatrix) matrix = fs::absolute(matrix).string();
	if (doRecCap) recCap = fs::absolute(recCap).string();
	if (doRecAudio) recAudio = fs::absolute(recAudio).string();
	if (!reportFile.empty()) reportFile = fs::absolute(reportFile).string();
	if (!trustCa.empty()) trustCa = fs::absolute(trustCa).string();
	if (!media.empty() && media.find("://") == std::string::npos) media = fs::absolute(media).string();
	if (!record.empty()) record = fs::absolute(record).string();
	if (doDual) {
		dual.folder = fs::absolute(dual.folder);
		dual.media = media;
		if (!videoEncoder.empty()) dual.videoEncoder = videoEncoder;
	}
	stage = fs::absolute(stage);

	RuntimeConfig cfg;
	cfg.stageRoot = stage;
	cfg.adapter = adapter;

	for (int c = 1; c <= cycles; ++c) {
		const long memBefore = bnum_allocs();
		auto rt = ObsRuntime::create(cfg);
		if (!rt) {
			std::fprintf(stderr, "engine_probe: %s: %s\n", rt.error.code.c_str(), rt.error.message.c_str());
			for (const auto &l : rt.error.logTail)
				std::fprintf(stderr, "  | %s\n", l.c_str());
			return rt.error.code == "graphics_unsupported" ? 77 : 2;
		}
		ObsRuntime &engine = **rt.value;
		if (vcam)
			return runVirtualCamProbe(engine, hold);
		if (!streamUrl.empty() || !streamUrls.empty()) {
			const int rc = !streamUrls.empty() ? runMultiStreamProbe(engine, streamUrls, streamKey, secondKbps, videoEncoder) :
				runStreamProbe(engine, {streamUrl, streamKey, seconds, delaySec, expectReconnect, expectError, retries, stopIn, sessions, trustCa, reportFile, service});
			rt.value->reset();
			// A host with several addresses (localhost): the module frees the slower attempts on a thread of its own, up to seconds later.
			for (int i = 0; i < 100 && bnum_allocs() > memBefore; ++i)
				std::this_thread::sleep_for(std::chrono::milliseconds(50));
			const int leaks = static_cast<int>(bnum_allocs() - memBefore);
			std::printf("%s nothing left in memory after shutdown (%d blocks)\n", leaks ? "FAIL" : "PASS", leaks);
			return rc ? rc : leaks ? 2 : 0;
		}
		if (doDual) {
			const int rc = runDualCanvasProbe(engine, dual);
			if (GetEnvironmentVariableA("GETUP_PROBE_LOG", nullptr, 0) > 0)
				for (const auto &l : engine.logLines())
					std::fprintf(stderr, "  | %s\n", l.c_str());
			rt.value->reset();
			const int leaks = ObsRuntime::lastShutdownLeakCount();
			std::printf("%s nothing left after shutdown (%d blocks, %d test sources)\n", leaks || liveTestSources() ? "FAIL" : "PASS", leaks, liveTestSources());
			return rc ? rc : leaks || liveTestSources() ? 2 : 0;
		}
		if (doRecAudio)
			return runAudioProbe(engine, audioMode, recAudio, seconds, mic, reportFile);
		if (doRecCap) {
			std::string report;
			const int rc = recordCapture(engine, kind, kind == "address" ? media : exe, recCap, duration, report);
			std::puts(report.c_str());
			return rc;
		}
		if (doMatrix) {
			int failures = 0;
			MatrixOptions mo;
			mo.mediaFile = media;
			mo.includeCamera = camera;
			mo.gameExe = exe;
			const std::string json = runCaptureMatrix(engine, mo, failures);
			std::ofstream f(matrix, std::ios::binary);
			f << json;
			std::fputs(json.c_str(), stdout);
			if (GetEnvironmentVariableA("GETUP_PROBE_LOG", nullptr, 0) > 0)
				for (const auto &l : engine.logLines())
					std::fprintf(stderr, "  | %s\n", l.c_str());
			return (f && failures == 0) ? 0 : 2;
		}
		if (caps) {
			const std::string json = engine.capabilitiesJson();
			if (out.empty()) {
				std::fputs(json.c_str(), stdout);
			} else {
				std::ofstream f(out, std::ios::binary);
				f << json;
				if (!f) {
					std::fprintf(stderr, "engine_probe: cannot write %s\n", out.c_str());
					return 2;
				}
			}
			std::printf("capabilities ok (libobs 33 runtime started)\n");
			return 0; // runtime destroyed here: orderly shutdown
		}

		RecordingRequest req;
		req.outputPath = cyclePath(record, c, cycles);
		req.durationSeconds = duration;
		const RecordingResult r = sw ? recordSwitchSession(engine, req.outputPath) : fade ? recordFadeSession(engine, req.outputPath) : filters ? recordFilterSession(engine, req.outputPath) : replay ? recordReplaySession(engine, req.outputPath) : !tracksContainer.empty() ? recordTracksSession(engine, req.outputPath, tracksContainer) : recordFixture(engine, req);
		std::printf("cycle %d/%d: %s frames=%d stopCode=%d file=%s\n", c, cycles, r.ok ? "OK" : "FAILED", r.totalFrames,
			    r.stopCode, req.outputPath.string().c_str());
		if (!r.ok) {
			std::fprintf(stderr, "engine_probe: %s: %s\n", r.error.code.c_str(), r.error.message.c_str());
			return 2;
		}
		if (GetEnvironmentVariableA("GETUP_PROBE_LOG", nullptr, 0) > 0) // diagnostics only: sanitized libobs log of this cycle
			for (const auto &l : engine.logLines())
				std::fprintf(stderr, "  | %s\n", l.c_str());
		rt.value->reset(); // full shutdown between cycles
		std::printf("  after shutdown: leaks=%d liveFixtures=%d workingSetKB=%zu\n", ObsRuntime::lastShutdownLeakCount(),
			    liveTestSources(), workingSetKb());
	}
	return 0;
}
