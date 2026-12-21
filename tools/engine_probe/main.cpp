// getup_engine_probe: console proof of the real media engine (P01).
//   --capabilities [--out <json>]           start the engine, write the capability report
//   --record-fixture <file.mkv>             record the synthetic pattern+tone fixture
//       [--duration-seconds N] [--adapter N] [--cycles N]
//   --switch                                with --record-fixture: record a Studio session instead (P02-05):
//                                           red -> blue cut, source added + deleted while recording, back to red
//   --capture-matrix <out.json> [--media f] [--include-camera] [--exe <game.exe>]   one real instance per source class, PASS/SKIP/FAIL
//   --record-audio <file.mkv> --audio-mode tone|devices [--seconds N] [--mic <device id|default>] [--report f.json]   E2: Recorder + AudioMixer
//   --stream <rtmp(s) url> --key K [--seconds N] [--delay S] [--expect-reconnect] [--report f.json]   E3: Streamer + AudioMixer to a (local) server
//   --stage <root>                          runtime root (default: two levels above this exe)
// Exit codes: 0 ok, 1 usage, 2 engine/recording failure, 77 graphics unsupported (ctest SKIP).
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dbghelp.h>
#include <psapi.h>

#include "AudioProbe.h"
#include "CaptureMatrix.h"
#include "ObsRuntime.h"
#include "Recording.h"
#include "StreamProbe.h"
#include "Studio.h"
#include "TestSources.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <chrono>
#include <string>
#include <thread>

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
	bool caps = false, sw = false, camera = false;
	std::string matrix, media, recCap, kind, exe, recAudio, audioMode, mic, reportFile, streamUrl, streamKey;
	bool expectReconnect = false;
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
		else if (a == "--key" && next()) streamKey = v;
		else if (a == "--delay" && next()) delaySec = std::atoi(v.c_str());
		else if (a == "--expect-reconnect") expectReconnect = true;
		else if (a == "--seconds" && next()) seconds = std::atoi(v.c_str());
		else if (a == "--out" && next()) out = v;
		else if (a == "--record-fixture" && next()) record = v;
		else if (a == "--stage" && next()) stage = v;
		else if (a == "--duration-seconds" && next()) duration = std::atoi(v.c_str());
		else if (a == "--cycles" && next()) cycles = std::atoi(v.c_str());
		else if (a == "--adapter" && next()) adapter = static_cast<uint32_t>(std::atoi(v.c_str()));
		else return usage();
	}
	const bool doMatrix = !matrix.empty(), doRecCap = !recCap.empty(), doRecAudio = !recAudio.empty();
	if (!streamUrl.empty()) {
		if (doMatrix || doRecCap || doRecAudio || caps || !record.empty() || sw || streamKey.empty() || seconds < 1 || seconds > 600 || delaySec < 0 || delaySec > 900) return usage();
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
	if (!media.empty()) media = fs::absolute(media).string();
	if (!record.empty()) record = fs::absolute(record).string();
	stage = fs::absolute(stage);

	RuntimeConfig cfg;
	cfg.stageRoot = stage;
	cfg.adapter = adapter;

	for (int c = 1; c <= cycles; ++c) {
		auto rt = ObsRuntime::create(cfg);
		if (!rt) {
			std::fprintf(stderr, "engine_probe: %s: %s\n", rt.error.code.c_str(), rt.error.message.c_str());
			for (const auto &l : rt.error.logTail)
				std::fprintf(stderr, "  | %s\n", l.c_str());
			return rt.error.code == "graphics_unsupported" ? 77 : 2;
		}
		ObsRuntime &engine = **rt.value;
		if (!streamUrl.empty())
			return runStreamProbe(engine, streamUrl, streamKey, seconds, delaySec, expectReconnect, reportFile);
		if (doRecAudio)
			return runAudioProbe(engine, audioMode, recAudio, seconds, mic, reportFile);
		if (doRecCap) {
			std::string report;
			const int rc = recordCapture(engine, kind, exe, recCap, duration, report);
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
		const RecordingResult r = sw ? recordSwitchSession(engine, req.outputPath) : recordFixture(engine, req);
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
