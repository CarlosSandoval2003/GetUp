// getup_engine_probe: console proof of the real media engine (P01).
//   --capabilities [--out <json>]           start the engine, write the capability report
//   --record-fixture <file.mkv>             record the synthetic pattern+tone fixture
//       [--duration-seconds N] [--adapter N] [--cycles N]
//   --stage <root>                          runtime root (default: two levels above this exe)
// Exit codes: 0 ok, 1 usage, 2 engine/recording failure, 77 graphics unsupported (ctest SKIP).
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dbghelp.h>
#include <psapi.h>

#include "ObsRuntime.h"
#include "Recording.h"
#include "TestSources.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>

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

} // namespace

int main(int argc, char **argv)
{
	SetUnhandledExceptionFilter(crashFilter);
	std::setvbuf(stdout, nullptr, _IONBF, 0); // keep progress visible if the engine ever crashes
	std::string out, record;
	fs::path stage;
	bool caps = false;
	int duration = 5, cycles = 1;
	uint32_t adapter = 0;
	for (int i = 1; i < argc; ++i) {
		const std::string a = argv[i];
		std::string v;
		auto next = [&] { return i + 1 < argc && (v = argv[++i], true); };
		if (a == "--capabilities") caps = true;
		else if (a == "--out" && next()) out = v;
		else if (a == "--record-fixture" && next()) record = v;
		else if (a == "--stage" && next()) stage = v;
		else if (a == "--duration-seconds" && next()) duration = std::atoi(v.c_str());
		else if (a == "--cycles" && next()) cycles = std::atoi(v.c_str());
		else if (a == "--adapter" && next()) adapter = static_cast<uint32_t>(std::atoi(v.c_str()));
		else return usage();
	}
	if (caps == !record.empty() || cycles < 1 || (caps && cycles != 1)) return usage();
	if (stage.empty()) stage = defaultStage();
	// ObsRuntime::create changes the working directory (libobs data lookup): pin user paths first.
	if (!out.empty()) out = fs::absolute(out).string();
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
		const RecordingResult r = recordFixture(engine, req);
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
