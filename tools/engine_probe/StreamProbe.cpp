#include "StreamProbe.h"

#include "Audio.h"
#include "Streamer.h"
#include "Studio.h"
#include "TestSources.h"

#include <obs.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <thread>

#define NOMINMAX
#include <Windows.h>
#include <wincrypt.h>

using namespace getup::obs;
using Clock = std::chrono::steady_clock;

namespace {
const char *name(StreamState s)
{
	static const char *n[] = {"idle", "connecting", "live", "reconnecting", "stopping"};
	return n[int(s)];
}

PCCERT_CONTEXT testCa = nullptr;
HCERTSTORE WINAPI testRootStore(HCRYPTPROV_LEGACY, LPCWSTR)
{
	HCERTSTORE store = CertOpenStore(CERT_STORE_PROV_MEMORY, 0, 0, CERT_STORE_CREATE_NEW_FLAG, nullptr);
	CertAddCertificateContextToStore(store, testCa, CERT_STORE_ADD_ALWAYS, nullptr);
	return store;
}

// The streaming module reads the trusted authorities from the Windows ROOT store. Its import of that call is pointed at a store
// with only the test authority, so a valid certificate can be tested without adding one to the user's Windows.
bool trustOnly(const std::string &derFile)
{
	std::ifstream f(derFile, std::ios::binary);
	const std::string der((std::istreambuf_iterator<char>(f)), {});
	testCa = CertCreateCertificateContext(X509_ASN_ENCODING, reinterpret_cast<const BYTE *>(der.data()), static_cast<DWORD>(der.size()));
	auto *base = reinterpret_cast<BYTE *>(GetModuleHandleW(L"obs-outputs.dll"));
	HMODULE crypt = GetModuleHandleW(L"crypt32.dll");
	if (!testCa || !base || !crypt)
		return false;
	auto *nt = reinterpret_cast<IMAGE_NT_HEADERS *>(base + reinterpret_cast<IMAGE_DOS_HEADER *>(base)->e_lfanew);
	const auto &iat = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IAT];
	auto *real = reinterpret_cast<void *>(GetProcAddress(crypt, "CertOpenSystemStoreW"));
	auto **slot = reinterpret_cast<void **>(base + iat.VirtualAddress), **end = slot + iat.Size / sizeof(void *);
	slot = std::find(slot, end, real);
	DWORD old = 0;
	if (slot == end || !VirtualProtect(slot, sizeof *slot, PAGE_READWRITE, &old))
		return false;
	*slot = reinterpret_cast<void *>(&testRootStore);
	return VirtualProtect(slot, sizeof *slot, old, &old);
}

// The pattern and the tone on air.
struct TestProgram {
	Studio studio;
	AudioMixer mixer;
	bool ok = false;
	explicit TestProgram(ObsRuntime &engine) : studio(engine), mixer(engine)
	{
		auto scene = studio.createScene("Stream probe");
		auto pat = studio.createSource(kTestPatternId, "Pattern");
		ok = scene && pat && studio.addItem(*scene.value, *pat.value) && studio.setProgramScene(*scene.value).ok() &&
		     mixer.addStrip({"tone", "Test tone", kTestToneId, 1}).ok() && mixer.setDevice("tone", "on").ok();
		if (!ok)
			std::fprintf(stderr, "stream probe: could not put the test picture and tone on air\n");
	}
};

struct EncoderLoad {
	int video = 0, audio = 0;
	uint32_t frames = 0; // encoded by all the video encoders since each one was created
};
EncoderLoad encoderLoad() // what libobs really holds, not what GetUp believes
{
	EncoderLoad l;
	obs_enum_encoders([](void *p, obs_encoder_t *e) {
		auto &l = *static_cast<EncoderLoad *>(p);
		if (obs_encoder_get_type(e) == OBS_ENCODER_VIDEO)
			++l.video, l.frames += obs_encoder_get_encoded_frames(e);
		else
			++l.audio;
		return true;
	}, &l);
	return l;
}

double processCpuSeconds()
{
	FILETIME created, exited, kernel, user;
	GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user);
	auto s = [](FILETIME t) { return ((uint64_t(t.dwHighDateTime) << 32) | t.dwLowDateTime) / 1e7; };
	return s(kernel) + s(user);
}
} // namespace

int runMultiStreamProbe(ObsRuntime &engine, const std::vector<std::string> &servers, const std::string &key, int secondKbps, const std::string &videoEncoder)
{
	int failures = 0;
	auto check = [&](bool ok, const char *what, const std::string &detail = {}) {
		std::printf("%s %s %s\n", ok ? "PASS" : "FAIL", what, detail.c_str());
		std::fflush(stdout);
		failures += !ok;
	};
	auto pause = [](int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); };
	TestProgram program(engine);
	if (!program.ok)
		return 2;
	{
		Streamer a(engine), b(engine), c(engine);
		auto start = [&](Streamer &s, size_t server) {
			StreamConfig cfg;
			cfg.server = servers[server];
			cfg.key = key;
			cfg.reconnectRetries = 0;
			if (!videoEncoder.empty())
				cfg.videoEncoderId = videoEncoder;
			if (server > 0)
				cfg.videoBitrateKbps = secondKbps;
			const Status st = s.start(cfg);
			check(st.ok(), ("stream to server " + std::to_string(server + 1) + " starts").c_str(), st.error.message);
		};
		auto wait = [&](Streamer &s, StreamState want, const char *what) {
			const auto end = Clock::now() + std::chrono::seconds(15);
			while (s.info().state != want && Clock::now() < end)
				pause(20);
			check(s.info().state == want && s.info().lastError.empty(), what, s.info().lastError);
		};
		auto sends = [&](Streamer &s, const char *what) { // counted at the connection
			const StreamInfo x = s.info();
			pause(4000); // a stream that joins waits for the next keyframe, up to 2 s
			const StreamInfo y = s.info();
			check(y.state == StreamState::Live && y.bytes > x.bytes + 300000 && y.droppedFrames == 0, what, std::to_string((y.bytes - x.bytes) / 1024) + " KB in 4 s");
		};

		start(a, 0);
		wait(a, StreamState::Live, "A is live");
		pause(2000);
		start(b, 1);
		wait(b, StreamState::Live, "B joins while A is live");
		pause(1000);
		const EncoderLoad l0 = encoderLoad();
		const double cpu0 = processCpuSeconds();
		const auto t0 = Clock::now();
		pause(4000);
		const EncoderLoad l1 = encoderLoad();
		const double sec = std::chrono::duration<double>(Clock::now() - t0).count(), cpu = (processCpuSeconds() - cpu0) / sec;
		const double fps = (l1.frames - l0.frames) / sec;
		const int want = secondKbps == StreamConfig{}.videoBitrateKbps ? 1 : 2;
		std::printf("load %d %d %.1f %.2f\n", l1.video, l1.audio, fps, cpu); // read by verify-stream.py
		check(l1.video == want && l1.audio == 1, "encoders at work", std::to_string(l1.video) + " video, " + std::to_string(l1.audio) + " audio");
		check(fps > 58.0 * want && fps < 62.0 * want, "frames encoded per second by all of them", std::to_string(fps));

		if (servers.size() >= 4) {
			b.stop();
			wait(b, StreamState::Idle, "B leaves");
			sends(a, "A goes on");
			start(b, 2);
			wait(b, StreamState::Live, "B comes back");
			a.stop();
			wait(a, StreamState::Idle, "A, which created the encoders, leaves");
			sends(b, "B goes on");
			start(c, 3);
			pause(1000);
			check(c.info().state == StreamState::Connecting, "C is still connecting");
			b.stop();
			wait(b, StreamState::Idle, "B leaves before C is connected");
			check(c.info().state == StreamState::Connecting, "and C still is");
			wait(c, StreamState::Live, "C is live");
			pause(1000);
			sends(c, "C sends, although nobody else held the encoders");
			c.stop();
			wait(c, StreamState::Idle, "C leaves");
		}
		for (Streamer *s : {&a, &b})
			s->stop();
		wait(a, StreamState::Idle, "A has ended");
		wait(b, StreamState::Idle, "B has ended");
		const EncoderLoad end = encoderLoad();
		check(end.video == 0 && end.audio == 0, "no encoder is left", std::to_string(end.video + end.audio));
	}
	return failures ? 2 : 0;
}

int runStreamProbe(ObsRuntime &engine, const StreamProbeOptions &opt)
{
	const bool expectReconnect = opt.expectReconnect, expectError = !opt.expectError.empty();
	if (!opt.trustCa.empty() && !trustOnly(opt.trustCa)) {
		std::fprintf(stderr, "stream probe: could not use the test certificate\n");
		return 2;
	}
	int failures = 0;
	auto check = [&](bool ok, const char *what, const std::string &detail = {}) {
		std::printf("%s %s %s\n", ok ? "PASS" : "FAIL", what, detail.c_str());
		failures += !ok;
	};
	TestProgram program(engine);
	if (!program.ok)
		return 2;
	Streamer streamer(engine);
	StreamConfig cfg;
	cfg.server = opt.server;
	cfg.key = opt.key;
	cfg.service = opt.service;
	cfg.delaySec = opt.delaySec;
	const bool stopInRetry = opt.stopIn == "reconnecting", givesUp = expectError && opt.retries >= 0;
	cfg.reconnectRetries = opt.retries >= 0 ? opt.retries : expectReconnect || expectError || stopInRetry ? 20 : 0; // 20 is GetUp's default: a refused stream must not retry
	cfg.reconnectSec = 1;

	auto waitState = [&](StreamState want, int sec) {
		const auto end = Clock::now() + std::chrono::seconds(sec);
		while (streamer.info().state != want && Clock::now() < end)
			std::this_thread::sleep_for(std::chrono::milliseconds(20));
		return streamer.info().state == want;
	};
	int ended = 0;
	for (int s = 1; s < opt.sessions; ++s) {
		const bool live = streamer.start(cfg).ok() && waitState(StreamState::Live, 10);
		std::this_thread::sleep_for(std::chrono::milliseconds(300));
		streamer.stop();
		ended += waitState(StreamState::Idle, 10) && live && streamer.info().lastError.empty();
	}
	if (opt.sessions > 1)
		check(ended == opt.sessions - 1, "short streams, one after another", std::to_string(ended) + " of " + std::to_string(opt.sessions - 1));

	const auto t0 = Clock::now();
	auto ms = [&] { return int(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t0).count()); };
	const Status st = streamer.start(cfg);
	check(st.ok(), "stream starts", st.error.message);
	if (!st.ok())
		return 2;

	std::string timeline;
	StreamState last = StreamState::Idle;
	double maxKbps = 0;
	int liveAtMs = -1, maxDropped = 0, reconnects = 0, sampled = 0;
	StreamInfo i;
	while (ms() < opt.seconds * 1000) {
		std::this_thread::sleep_for(std::chrono::milliseconds(100));
		i = streamer.info();
		if (i.state != last) {
			timeline += std::string(timeline.empty() ? "" : ">") + name(i.state);
			last = i.state;
			if (i.state == StreamState::Live && liveAtMs < 0)
				liveAtMs = ms();
		}
		maxKbps = std::max(maxKbps, i.kbps);
		maxDropped = std::max(maxDropped, i.droppedFrames);
		reconnects = std::max(reconnects, i.reconnects);
		if (ms() / 1000 > sampled) {
			sampled = ms() / 1000;
			std::printf("sample %d %s %.0f %d %.2f\n", sampled, name(i.state), i.kbps, i.droppedFrames, i.congestion);
			std::fflush(stdout);
		}
		if (i.state == StreamState::Idle)
			break;
	}
	const StreamState before = i.state;
	std::printf("timeline %s, live at %d ms, max %.0f kbps, dropped %d, reconnects %d\n", timeline.c_str(), liveAtMs, maxKbps, maxDropped, reconnects);
	if (!expectError && opt.stopIn != "connecting")
		check(liveAtMs >= 0, "reached Live");
	if (expectError) {
		if (givesUp)
			check(liveAtMs >= 0 && reconnects >= 1, "lost the server and tried again", timeline);
		else
			check(liveAtMs < 0 && reconnects == 0, "never Live, no retries", timeline);
		check(before == StreamState::Idle, "ended by itself", name(before));
		check(i.lastError.find(opt.expectError) != std::string::npos, "the error says why", i.lastError);
		check(i.lastError.find(opt.key) == std::string::npos, "the key is not in the error");
	} else if (!opt.stopIn.empty()) {
		check(opt.stopIn == name(before), "in the state to stop from", timeline);
	} else if (expectReconnect) {
		check(reconnects >= 1 && timeline.find("reconnecting") != std::string::npos, "saw the connection drop", timeline);
		check(before == StreamState::Live, "back to Live after the server returned", name(before));
	} else {
		check(before == StreamState::Live && reconnects == 0, "stayed Live for the whole session", timeline);
	}
	streamer.stop();
	const auto sd = Clock::now();
	while (streamer.info().state != StreamState::Idle && Clock::now() - sd < std::chrono::seconds(40))
		std::this_thread::sleep_for(std::chrono::milliseconds(1)); // often: libobs may tell the end twice, first as a failure
	const int stopMs = int(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - sd).count());
	i = streamer.info();
	check(i.state == StreamState::Idle, "stream stops", std::to_string(stopMs) + " ms");
	if (!expectError)
		check(i.lastError.empty() && i.stopCode == 0, "clean end", i.lastError);
	if (stopInRetry) { // long enough for the next retry, had Stop not cancelled it; the script counts the calls to the server
		std::this_thread::sleep_for(std::chrono::seconds(5));
		check(streamer.info().state == StreamState::Idle, "stays stopped");
	}
	bool leaked = false;
	for (const std::string &l : engine.logLines())
		leaked |= l.find(opt.key) != std::string::npos;
	check(!leaked, "the key is not in the engine log");

	char buf[640];
	std::snprintf(buf, sizeof buf,
		      "{\n  \"timeline\": \"%s\",\n  \"liveAtMs\": %d,\n  \"maxKbps\": %.0f,\n  \"droppedFrames\": %d,\n  \"reconnects\": %d,\n  \"frames\": %d,\n  \"bytes\": %llu,\n  \"stopMs\": %d,\n  \"keyInLog\": %s,\n  \"failures\": %d\n}\n",
		      timeline.c_str(), liveAtMs, maxKbps, maxDropped, reconnects, i.frames, (unsigned long long)i.bytes, stopMs, leaked ? "true" : "false", failures);
	if (!opt.reportPath.empty())
		std::ofstream(opt.reportPath, std::ios::binary) << buf;
	return failures ? 2 : 0;
}
