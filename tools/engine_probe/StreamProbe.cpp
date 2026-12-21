#include "StreamProbe.h"

#include "Audio.h"
#include "Streamer.h"
#include "Studio.h"
#include "TestSources.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <thread>

using namespace getup::obs;
using Clock = std::chrono::steady_clock;

namespace {
const char *name(StreamState s)
{
	static const char *n[] = {"idle", "connecting", "live", "reconnecting", "stopping"};
	return n[int(s)];
}
} // namespace

int runStreamProbe(ObsRuntime &engine, const std::string &server, const std::string &key, int seconds, int delaySec, bool expectReconnect,
		   const std::string &reportPath)
{
	int failures = 0;
	auto check = [&](bool ok, const char *what, const std::string &detail = {}) {
		std::printf("%s %s %s\n", ok ? "PASS" : "FAIL", what, detail.c_str());
		failures += !ok;
	};
	Studio studio(engine);
	auto scene = studio.createScene("Stream probe");
	auto pat = studio.createSource(kTestPatternId, "Pattern");
	if (!scene || !pat || !studio.addItem(*scene.value, *pat.value) || !studio.setProgramScene(*scene.value).ok()) {
		std::fprintf(stderr, "stream probe: could not put a scene on air\n");
		return 2;
	}
	AudioMixer mixer(engine);
	if (!mixer.addStrip({"tone", "Test tone", kTestToneId, 1}).ok() || !mixer.setDevice("tone", "on").ok()) {
		std::fprintf(stderr, "stream probe: could not start the tone\n");
		return 2;
	}
	Streamer streamer(engine);
	StreamConfig cfg;
	cfg.server = server;
	cfg.key = key;
	cfg.delaySec = delaySec;
	cfg.reconnectRetries = expectReconnect ? 20 : 0;
	cfg.reconnectSec = 1;

	const auto t0 = Clock::now();
	auto ms = [&] { return int(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t0).count()); };
	const Status st = streamer.start(cfg);
	check(st.ok(), "stream starts", st.error.message);
	if (!st.ok())
		return 2;

	std::string timeline;
	StreamState last = StreamState::Idle;
	double maxKbps = 0;
	int liveAtMs = -1, maxDropped = 0, reconnects = 0;
	StreamInfo i;
	while (ms() < seconds * 1000) {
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
		if (i.state == StreamState::Idle)
			break;
	}
	const StreamState before = i.state;
	std::printf("timeline %s, live at %d ms, max %.0f kbps, dropped %d, reconnects %d\n", timeline.c_str(), liveAtMs, maxKbps, maxDropped, reconnects);
	check(liveAtMs >= 0, "reached Live");
	if (expectReconnect) {
		check(reconnects >= 1 && timeline.find("reconnecting") != std::string::npos, "saw the connection drop", timeline);
		check(before == StreamState::Live, "back to Live after the server returned", name(before));
	} else {
		check(before == StreamState::Live && reconnects == 0, "stayed Live for the whole session", timeline);
	}
	streamer.stop();
	const auto sd = Clock::now();
	while (streamer.info().state != StreamState::Idle && Clock::now() - sd < std::chrono::seconds(30))
		std::this_thread::sleep_for(std::chrono::milliseconds(50));
	const int stopMs = int(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - sd).count());
	i = streamer.info();
	check(i.state == StreamState::Idle, "stream stops", std::to_string(stopMs) + " ms");
	check(i.lastError.empty() && i.stopCode == 0, "clean end", i.lastError);
	bool leaked = false;
	for (const std::string &l : engine.logLines())
		leaked |= l.find(key) != std::string::npos;
	check(!leaked, "the key is not in the engine log");

	char buf[640];
	std::snprintf(buf, sizeof buf,
		      "{\n  \"timeline\": \"%s\",\n  \"liveAtMs\": %d,\n  \"maxKbps\": %.0f,\n  \"droppedFrames\": %d,\n  \"reconnects\": %d,\n  \"frames\": %d,\n  \"bytes\": %llu,\n  \"stopMs\": %d,\n  \"keyInLog\": %s,\n  \"failures\": %d\n}\n",
		      timeline.c_str(), liveAtMs, maxKbps, maxDropped, reconnects, i.frames, (unsigned long long)i.bytes, stopMs, leaked ? "true" : "false", failures);
	if (!reportPath.empty())
		std::ofstream(reportPath, std::ios::binary) << buf;
	return failures ? 2 : 0;
}
