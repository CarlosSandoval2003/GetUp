#include "AudioProbe.h"

#include "Audio.h"
#include "Recorder.h"
#include "SourceCatalog.h"
#include "Studio.h"
#include "TestSources.h"

#include <obs.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <thread>

using namespace getup::obs;
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

namespace {

struct Seen {
	float maxPeak = kSilenceDb, minPeak = 0;
	int samples = 0, receiving = 0;
};

// Polls the owner-thread meter for `ms`, the way the UI does (atomics only). The first `settleMs` are not counted.
Seen observe(AudioMixer &mixer, const std::string &key, int ms, int settleMs = 0)
{
	Seen s;
	const auto t0 = Clock::now();
	while (Clock::now() - t0 < std::chrono::milliseconds(ms)) {
		std::this_thread::sleep_for(std::chrono::milliseconds(33));
		if (Clock::now() - t0 < std::chrono::milliseconds(settleMs))
			continue;
		const Levels l = mixer.levels(key);
		const float p = std::max(l.peakDb[0], l.peakDb[1]);
		s.maxPeak = std::max(s.maxPeak, p);
		s.minPeak = s.samples ? std::min(s.minPeak, p) : p;
		++s.samples;
		s.receiving += l.receiving;
	}
	return s;
}

bool waitFor(const std::function<bool()> &cond, int ms)
{
	const auto t0 = Clock::now();
	while (Clock::now() - t0 < std::chrono::milliseconds(ms)) {
		if (cond())
			return true;
		std::this_thread::sleep_for(std::chrono::milliseconds(20));
	}
	return cond();
}

} // namespace

int runAudioProbe(ObsRuntime &engine, const std::string &mode, const std::string &path, int seconds, const std::string &micDevice,
		  const std::string &reportPath)
{
	const fs::path file = fs::absolute(path);
	std::error_code ec;
	fs::remove(file, ec); // the Recorder never overwrites; this probe owns its output name
	if (mode != "tone" && mode != "devices" && mode != "app") {
		std::fprintf(stderr, "audio probe: mode must be tone, devices or app (--mic <program.exe>)\n");
		return 2;
	}
	int failures = 0;
	auto check = [&](bool ok, const char *what, const std::string &detail = {}) {
		std::printf("%s %s %s\n", ok ? "PASS" : "FAIL", what, detail.c_str());
		failures += !ok;
	};
	std::string json = "{\n  \"mode\": \"" + mode + "\",\n";

	Studio studio(engine);
	auto scene = studio.createScene("Audio probe");
	auto color = studio.createSource("color_source_v3", "Gray", R"({"color":4283782485,"width":1920,"height":1080})");
	if (!scene || !color || !studio.addItem(*scene.value, *color.value) || !studio.setProgramScene(*scene.value).ok()) {
		std::fprintf(stderr, "audio probe: could not put a scene on air\n");
		return 2;
	}
	AudioMixer mixer(engine);
	Recorder rec(engine);
	RecorderConfig cfg;
	cfg.directory = file.parent_path();
	cfg.filenameFormat = file.stem().string();
	cfg.container = file.extension() == ".mp4" ? "mp4" : "mkv";

	auto startRecording = [&] {
		const Status st = rec.start(cfg);
		check(st.ok(), "recorder starts", st.error.message);
		return st.ok() && waitFor([&] { return rec.info().state == RecorderState::Recording; }, 10000);
	};
	auto stopRecording = [&] {
		rec.stop();
		check(waitFor([&] { return rec.info().state == RecorderState::Idle; }, 25000), "recording finalizes");
		const RecorderInfo i = rec.info();
		check(i.lastError.empty() && fs::exists(i.path), "file written", i.path.string());
		std::printf("file %s\n", i.path.string().c_str());
		json += "  \"file\": \"" + i.path.filename().string() + "\",\n";
	};

	if (mode == "tone") {
		Status a = mixer.addStrip({"tone", "Test tone", kTestToneId, 1});
		Status b = a.ok() ? mixer.setDevice("tone", "on") : a;
		check(b.ok(), "tone strip on", b.error.message);
		if (!b.ok())
			return 2;
		check(waitFor([&] { return mixer.levels("tone").receiving; }, 3000), "meter receives audio from the strip");
		// P03-01: balance, sync and monitoring reach the live source. Silent fader while monitoring, so nothing is heard.
		mixer.setVolumeDb("tone", -20);
		mixer.setBalance("tone", -1);
		observe(mixer, "tone", 300);
		const Levels left = mixer.levels("tone");
		check(left.peakDb[0] > -40 && left.peakDb[1] < -90, "balance full left silences the right channel",
		      std::to_string(left.peakDb[0]) + " / " + std::to_string(left.peakDb[1]));
		mixer.setBalance("tone", 0);
		mixer.setVolumeDb("tone", kFaderMinDb);
		check(mixer.setSyncMs("tone", 250).ok() && mixer.setMonitor("tone", Monitor::Only).ok(), "sync offset and monitor only accepted");
		{
			SourceRef live(obs_get_output_source(1));
			check(live && obs_source_get_sync_offset(live.get()) == 250000000, "sync offset reaches the source");
			check(live && obs_source_get_monitoring_enabled(live.get()) && obs_source_get_audio_mixers(live.get()) == 0,
			      "monitor only is left out of every track");
			mixer.setMonitor("tone", Monitor::Off);
			check(live && !obs_source_get_monitoring_enabled(live.get()) && obs_source_get_audio_mixers(live.get()) == 1,
			      "monitoring off puts the strip back on its track");
		}
		check(!mixer.setSyncMs("tone", 30000).ok() && !mixer.setBalance("tone", 2).ok(), "out-of-range values refused");
		mixer.setSyncMs("tone", 0);
		mixer.setVolumeDb("tone", 0);
		// P03-02: a strip filter changes what is heard, survives Off/On and the save format, and resets.
		auto gain = mixer.addFilter("tone", "gain_filter", "Quieter");
		check(static_cast<bool>(gain), "gain filter added to the strip", gain.error.message);
		if (gain) {
			check(setProperty(mixer.filterPtr(*gain.value), "db", "-20").ok(), "filter setting accepted");
			mixer.setDevice("tone", "");
			mixer.setDevice("tone", "on");
			const Seen quiet = observe(mixer, "tone", 1200, 600);
			check(quiet.maxPeak > -28 && quiet.maxPeak < -24, "filter still applies after off and on", std::to_string(quiet.maxPeak));
			const std::string saved = mixer.exportFilters("tone");
			check(mixer.resetFilter(*gain.value).ok(), "filter reset");
			const Seen loud = observe(mixer, "tone", 1200, 600);
			check(loud.maxPeak > -8 && loud.maxPeak < -4, "reset restores the default gain", std::to_string(loud.maxPeak));
			check(mixer.importFilters("tone", saved).ok() && mixer.filters("tone").size() == 1, "saved filters load back");
			const Seen again = observe(mixer, "tone", 1200, 600);
			check(again.maxPeak > -28 && again.maxPeak < -24, "loaded filter keeps its setting", std::to_string(again.maxPeak));
			mixer.removeFilter(mixer.filters("tone").front().id);
		}
		check(!mixer.addFilter("tone", "color_filter_v2", "Nope"), "a video filter is refused on an audio input");
		check(mixer.monitorDevices().size() >= 1 && mixer.setMonitorDevice("default", "Default").ok(), "monitoring device list");
		if (!startRecording())
			return 2;
		// Peak of a 0.5-amplitude sine is -6.02 dBFS; the fader subtracts from it.
		const Seen s1 = observe(mixer, "tone", 2000, 600);
		check(s1.maxPeak > -8 && s1.maxPeak < -4, "0 dB: peak near -6 dBFS", std::to_string(s1.maxPeak));
		mixer.setVolumeDb("tone", -20);
		const Seen s2 = observe(mixer, "tone", 2000, 600);
		check(s2.maxPeak > -28 && s2.maxPeak < -24, "-20 dB fader: peak near -26 dBFS", std::to_string(s2.maxPeak));
		mixer.setMuted("tone", true);
		const Seen s3 = observe(mixer, "tone", 2000, 600); // informational: libobs keeps metering a muted source (like OBS)
		mixer.setMuted("tone", false);
		mixer.setVolumeDb("tone", 0);
		const Seen s4 = observe(mixer, "tone", 2000, 600);
		check(s4.maxPeak > -8 && s4.maxPeak < -4, "unmute at 0 dB: peak near -6 dBFS again", std::to_string(s4.maxPeak));
		stopRecording();
		char buf[256];
		std::snprintf(buf, sizeof buf, "  \"peakDb\": {\"unity\": %.2f, \"minus20\": %.2f, \"muted\": %.2f, \"unmuted\": %.2f},\n", s1.maxPeak,
			      s2.maxPeak, s3.maxPeak, s4.maxPeak);
		json += buf;
	} else if (mode == "app") { // P03-01: capture one running program; it must be playing sound
		check(mixer.addStrip({"app", "App Audio", "wasapi_process_output_capture", 4, "window"}).ok(), "application strip");
		check(mixer.setDevice("app", "x:x:" + micDevice).ok(), "program chosen", micDevice);
		Seen heard;
		const auto t0 = Clock::now();
		while (Clock::now() - t0 < std::chrono::seconds(seconds)) {
			const Seen s = observe(mixer, "app", 200);
			heard.maxPeak = std::max(heard.maxPeak, s.maxPeak);
		}
		check(heard.maxPeak > -80, "sound from that program is received", std::to_string(heard.maxPeak));
	} else {
		mixer.addStrip({"desktop", "Desktop Audio", "wasapi_output_capture", 1});
		if (!micDevice.empty())
			mixer.addStrip({"mic", "Mic/Aux", "wasapi_input_capture", 3});
		for (const char *key : {"desktop", "mic"}) {
			if (std::string(key) == "mic" && micDevice.empty())
				continue;
			const auto q0 = Clock::now();
			auto list = mixer.devices(key);
			const double ms = std::chrono::duration<double, std::milli>(Clock::now() - q0).count(); // runs on the UI thread every 2 s
			check(static_cast<bool>(list), "device list is available", std::string(key) + " (" + std::to_string(ms) + " ms)");
			json += std::string("  \"") + key + "DeviceCount\": " + std::to_string(list ? list.value->size() : 0) + ",\n";
			const Status st = mixer.setDevice(key, std::string(key) == "mic" ? micDevice : "default");
			check(st.ok(), "strip on", st.error.message);
		}
		if (!startRecording())
			return 2;
		const auto t0 = Clock::now();
		Seen desk, mic;
		while (Clock::now() - t0 < std::chrono::seconds(seconds)) {
			const Seen d = observe(mixer, "desktop", 100);
			desk.maxPeak = std::max(desk.maxPeak, d.maxPeak);
			desk.receiving += d.receiving;
			desk.samples += d.samples;
			if (!micDevice.empty()) {
				const Seen m = observe(mixer, "mic", 100);
				mic.maxPeak = std::max(mic.maxPeak, m.maxPeak);
				mic.receiving += m.receiving;
				mic.samples += m.samples;
			}
		}
		stopRecording();
		char buf[512];
		std::snprintf(buf, sizeof buf, "  \"desktop\": {\"maxPeakDb\": %.2f, \"receivingSamples\": %d, \"samples\": %d},\n", desk.maxPeak, desk.receiving, desk.samples);
		json += buf;
		if (!micDevice.empty()) {
			std::snprintf(buf, sizeof buf, "  \"mic\": {\"maxPeakDb\": %.2f, \"receivingSamples\": %d, \"samples\": %d},\n", mic.maxPeak, mic.receiving, mic.samples);
			json += buf;
		}
		std::printf("desktop: max peak %.1f dBFS, receiving %d/%d samples\n", desk.maxPeak, desk.receiving, desk.samples);
		if (!micDevice.empty())
			std::printf("mic: max peak %.1f dBFS, receiving %d/%d samples\n", mic.maxPeak, mic.receiving, mic.samples);
	}
	json += "  \"failures\": " + std::to_string(failures) + "\n}\n";
	if (!reportPath.empty())
		std::ofstream(reportPath, std::ios::binary) << json;
	return failures ? 2 : 0;
}
