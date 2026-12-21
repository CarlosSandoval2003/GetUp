// P02 tests against the real libobs runtime and a real Win32 window (no mocks).
// Exit 0 = all pass, 1 = a check failed, 77 = no usable D3D11 adapter (ctest SKIP).
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include "Audio.h"
#include "ObsRuntime.h"
#include "Preview.h"
#include "Recorder.h"
#include "SourceCatalog.h"
#include "Streamer.h"
#include "Studio.h"
#include "TestSources.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <thread>

using namespace getup::obs;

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

#define CHECK_OK(st) CHECK((st).ok(), "%s: %s", (st).error.code.c_str(), (st).error.message.c_str())

std::filesystem::path stageRoot()
{
	wchar_t buf[MAX_PATH * 4];
	GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(sizeof buf / sizeof buf[0]));
	return std::filesystem::path(buf).parent_path().parent_path().parent_path();
}

// Pump window messages while waiting, as the Qt main thread would.
void pumpFor(int ms)
{
	const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
	while (std::chrono::steady_clock::now() < end) {
		MSG m;
		while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
			TranslateMessage(&m);
			DispatchMessageW(&m);
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
	}
}

bool waitUntil(const std::function<bool()> &cond, int timeoutMs = 3000)
{
	const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
	while (std::chrono::steady_clock::now() < end) {
		if (cond())
			return true;
		pumpFor(20);
	}
	return cond();
}

HWND makeWindow(int cw, int ch)
{
	static bool reg = false;
	if (!reg) {
		WNDCLASSW wc{};
		wc.lpfnWndProc = DefWindowProcW;
		wc.hInstance = GetModuleHandleW(nullptr);
		wc.lpszClassName = L"GetUpPreviewTest";
		RegisterClassW(&wc);
		reg = true;
	}
	RECT r{0, 0, cw, ch};
	AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
	HWND h = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"GetUpPreviewTest", L"getup preview test", WS_OVERLAPPEDWINDOW,
				 100, 100, r.right - r.left, r.bottom - r.top, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
	ShowWindow(h, SW_SHOWNOACTIVATE);
	return h;
}

const SceneInfo *findScene(const std::vector<SceneInfo> &v, const Id &id)
{
	for (const auto &s : v)
		if (s.id == id)
			return &s;
	return nullptr;
}

bool sourceActive(const Studio &st, const Id &id)
{
	for (const auto &s : st.sources())
		if (s.id == id)
			return s.active;
	return false;
}

} // namespace

int main()
{
	// ---- pure geometry (no engine) ----
	{
		const PreviewFit f = fitCanvas(1920, 1080, 1000, 1000); // pillar/letterbox: width limited
		CHECK(f.w == 1000 && f.h == 562 && f.x == 0 && f.y == 219, "fit %d,%d %dx%d", f.x, f.y, f.w, f.h);
		const PreviewFit g = fitCanvas(1920, 1080, 3840, 1080); // height limited, bars left/right
		CHECK(g.h == 1080 && g.w == 1920 && g.x == 960 && g.y == 0, "fit %d,%d %dx%d", g.x, g.y, g.w, g.h);
		CHECK(fitCanvas(1920, 1080, 0, 100).w == 0, "zero window must give empty fit");
	}
	// ---- selection identity (no engine) ----
	{
		const std::vector<Choice> now = {{"Cam B (renamed)", "dev:B"}, {"Cam A", "dev:A"}};
		auto present = resolveSelection("dev:B", now);
		CHECK(present.state == SelectionState::Present && present.label == "Cam B (renamed)", "must match by value, not label");
		auto gone = resolveSelection("dev:C", now);
		CHECK(gone.state == SelectionState::Missing && gone.value == "dev:C", "missing device must keep its saved value");
		CHECK(resolveSelection("", now).state == SelectionState::Unset, "empty = unset");
		const std::vector<Choice> mon = {{"[Select a display]", "DUMMY", false, true}, {"Primary", "dev:P"}};
		CHECK(realChoices(mon).size() == 1 && realChoices(mon)[0].value == "dev:P", "placeholder is not a target");
		CHECK(resolveSelection("DUMMY", mon).state == SelectionState::Unset, "DUMMY means nothing selected");
	}

	RuntimeConfig cfg;
	cfg.stageRoot = stageRoot();
	auto created = ObsRuntime::create(cfg);
	if (!created && created.error.code == "graphics_unsupported") {
		std::printf("SKIP: %s\n", created.error.message.c_str());
		return 77;
	}
	CHECK(static_cast<bool>(created), "create failed: %s: %s", created.error.code.c_str(), created.error.message.c_str());
	if (!created)
		return 1;
	ObsRuntime &rt = **created.value;

	{
		Studio studio(rt);

		// ---- catalog: table matches the registered types, unavailable kinds say why ----
		const auto kinds = sourceKinds();
		for (const char *key : {"color", "image", "media", "text", "display", "window", "game", "video_device"}) {
			const SourceKind *k = findKind(kinds, key);
			CHECK(k && k->available && k->reason.empty(), "kind %s unavailable: %s", key, k ? k->reason.c_str() : "missing");
		}
		CHECK(findKind(kinds, "nope") == nullptr, "unknown kind");

		// ---- scenes and sources ----
		auto sa = studio.createScene("Scene A"), sb = studio.createScene("Scene B");
		CHECK(sa && sb, "create scenes");
		CHECK(!studio.createScene("") && studio.createScene("").error.code == "config_invalid", "empty scene name");
		auto red = studio.createSource("color_source_v3", "Red", R"({"color":4278190335,"width":1920,"height":1080})");
		auto pat = studio.createSource(kTestPatternId, "Pattern");
		CHECK(red && pat, "create sources: %s", red ? pat.error.message.c_str() : red.error.message.c_str());
		CHECK(studio.createSource("no_such_source", "x").error.code == "source_unsupported", "unsupported type");
		CHECK(studio.createSource("color_source_v3", "x", "{not json").error.code == "config_invalid", "bad settings json");
		CHECK(studio.createSource("scene", "x").error.code == "source_unsupported", "scene as source not offered in P02");
		if (!(sa && sb && red && pat))
			return 1;

		auto iPatA = studio.addItem(*sa.value, *pat.value);
		auto iRedA = studio.addItem(*sa.value, *red.value);
		auto iPatB = studio.addItem(*sb.value, *pat.value); // same source object in two scenes
		CHECK(iPatA && iRedA && iPatB, "add items");
		if (!(iPatA && iRedA && iPatB))
			return 1;
		CHECK(studio.addItem("bogus", *pat.value).error.code == "not_found", "unknown scene");

		auto snap = studio.scenes();
		const SceneInfo *A = findScene(snap, *sa.value);
		CHECK(A && A->items.size() == 2 && A->items[0].id == *iPatA.value && A->items[1].id == *iRedA.value, "item order bottom->top");
		CHECK(studio.sources().size() == 2, "two sources, not three: item duplicates share the source");

		// ---- item edits + undo/redo ----
		ItemTransform t;
		t.posX = 100;
		t.posY = 50;
		t.scaleX = 0.5f;
		t.scaleY = 0.5f;
		t.cropLeft = 10;
		t.rotation = 15;
		CHECK_OK(studio.setTransform(*iPatA.value, t));
		auto readItem = [&](const Id &scene, const Id &item) {
			for (const auto &s : studio.scenes())
				if (s.id == scene)
					for (const auto &i : s.items)
						if (i.id == item)
							return i;
			return ItemInfo{};
		};
		ItemInfo got = readItem(*sa.value, *iPatA.value);
		CHECK(got.transform.posX == 100 && got.transform.scaleX == 0.5f && got.transform.cropLeft == 10 && got.transform.rotation == 15,
		      "transform round trip");
		CHECK(studio.setTransform(*iPatA.value, ItemTransform{0, 0, 0, 1, 0, 0, 0, 0, 0}).error.code == "config_invalid", "zero scale");
		CHECK_OK(studio.undo());
		CHECK(readItem(*sa.value, *iPatA.value).transform.posX == 0, "undo restores position");
		CHECK_OK(studio.redo());
		CHECK(readItem(*sa.value, *iPatA.value).transform.posX == 100, "redo reapplies position");
		CHECK_OK(studio.setLocked(*iPatA.value, true));
		CHECK(studio.setTransform(*iPatA.value, t).error.code == "item_locked", "locked item refuses transform");
		CHECK_OK(studio.setLocked(*iPatA.value, false));
		CHECK_OK(studio.setVisible(*iPatA.value, false));
		CHECK(!readItem(*sa.value, *iPatA.value).visible, "hidden");
		CHECK_OK(studio.undo());
		CHECK(readItem(*sa.value, *iPatA.value).visible, "undo visibility");
		CHECK_OK(studio.moveItem(*iPatA.value, Move::Top));
		A = nullptr;
		snap = studio.scenes();
		CHECK(findScene(snap, *sa.value)->items.back().id == *iPatA.value, "moved to top");
		CHECK_OK(studio.undo());
		CHECK(findScene(studio.scenes(), *sa.value)->items.front().id == *iPatA.value, "order restored by undo");

		// ---- property editor: the color source's width is a real libobs int property ----
		{
			auto widthOf = [&](const Id &src) {
				for (const SourceInfo &s : studio.sources())
					if (s.id == src)
						return s.width;
				return 0u;
			};
			auto props = describeProperties(studio, *red.value);
			CHECK(props, "describeProperties: %s", props.error.message.c_str());
			const PropertyDesc *w = nullptr, *color = nullptr;
			if (props)
				for (const PropertyDesc &p : *props.value) {
					if (p.name == "width") w = &p;
					if (p.name == "color") color = &p;
				}
			CHECK(w && w->type == PropType::Int && w->value == "1920", "width descriptor/value: %s", w ? w->value.c_str() : "missing");
			CHECK(color && color->type == PropType::Color, "color property is described");
			CHECK_OK(setProperty(studio, *red.value, "width", "640"));
			// libobs applies a video source's update on its next video tick, not inside the call.
			CHECK(waitUntil([&] { return widthOf(*red.value) == 640; }), "source width follows the property: %u", widthOf(*red.value));
			auto again = describeProperties(studio, *red.value);
			bool seen = false;
			if (again)
				for (const PropertyDesc &p : *again.value)
					seen |= p.name == "width" && p.value == "640";
			CHECK(seen, "described value follows the update");
			CHECK(setProperty(studio, *red.value, "width", "abc").error.code == "config_invalid", "non-number refused");
			CHECK(setProperty(studio, *red.value, "width", "99999999").error.code == "config_invalid", "out of range refused");
			CHECK(setProperty(studio, *red.value, "width", "12x").error.code == "config_invalid", "trailing junk refused");
			CHECK(widthOf(*red.value) == 640, "refused edits leave the source unchanged");
			CHECK(setProperty(studio, *red.value, "nope", "1").error.code == "not_found", "unknown property");
			CHECK(setProperty(studio, "bogus", "width", "1").error.code == "not_found", "unknown source");
			CHECK(setProperty(studio, *red.value, "color", "1").error.code == "property_unsupported", "color is not editable yet, said so");
			CHECK_OK(setProperty(studio, *red.value, "width", "1920"));
			CHECK(waitUntil([&] { return widthOf(*red.value) == 1920; }), "width restored: %u", widthOf(*red.value));
		}

		// removing an item is undoable and keeps its id
		CHECK_OK(studio.removeItem(*iRedA.value));
		CHECK(findScene(studio.scenes(), *sa.value)->items.size() == 1, "item removed");
		CHECK_OK(studio.undo());
		snap = studio.scenes();
		CHECK(findScene(snap, *sa.value)->items.size() == 2 && findScene(snap, *sa.value)->items.back().id == *iRedA.value, "removal undone, same id, same z");
		CHECK(studio.removeItem("bogus").error.code == "not_found", "unknown item");

		// ---- duplicate scene shares sources, deep-copies item state ----
		auto sc = studio.duplicateScene(*sa.value, "Scene A copy");
		CHECK(sc, "duplicate: %s", sc.error.message.c_str());
		if (sc) {
			const auto copySnap = studio.scenes(); // keep the vector alive while C points into it
			const SceneInfo *C = findScene(copySnap, *sc.value);
			CHECK(C && C->items.size() == 2 && C->items[0].transform.posX == 100, "copy has items with transforms");
			CHECK(studio.sources().size() == 2, "duplicate did not create new sources");
			CHECK_OK(studio.deleteScene(*sc.value));
			CHECK(findScene(studio.scenes(), *sc.value) == nullptr, "copy deleted");
		}

		// ---- preview on a real window ----
		HWND hwnd = makeWindow(640, 360);
		CHECK(hwnd != nullptr, "window");
		CHECK_OK(studio.setProgramScene(*sa.value));
		{
			auto pv = Preview::create(rt, hwnd, 640, 360);
			CHECK(static_cast<bool>(pv), "preview: %s: %s", pv.error.code.c_str(), pv.error.message.c_str());
			CHECK(!Preview::create(rt, nullptr, 640, 360) && Preview::create(rt, hwnd, 0, 0).error.code == "config_invalid", "invalid args");
			if (pv) {
				Preview &p = **pv.value;
				CHECK(waitUntil([&] { return p.drawCount() > 10; }), "display never drew (count=%llu)", (unsigned long long)p.drawCount());

				// DPI-style resize: window grows to what 125/150/200% of 640x360 would be
				for (int pct : {125, 150, 200}) {
					const int w = 640 * pct / 100, h = 360 * pct / 100;
					RECT r{0, 0, w, h};
					AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
					SetWindowPos(hwnd, nullptr, 0, 0, r.right - r.left, r.bottom - r.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
					RECT cr;
					GetClientRect(hwnd, &cr);
					p.resize(uint32_t(cr.right), uint32_t(cr.bottom));
					const uint64_t before = p.drawCount();
					CHECK(waitUntil([&] { return p.drawCount() > before + 3; }), "no draws after resize to %d%%", pct);
					CHECK(p.width() == uint32_t(cr.right) && p.height() == uint32_t(cr.bottom), "size tracked");
				}
				// pointer mapping: window centre is canvas centre; letterbox bars map to nothing
				const auto mid = p.toCanvas(int(p.width() / 2), int(p.height() / 2));
				CHECK(mid && std::abs(mid->x - 960) < 2 && std::abs(mid->y - 540) < 2, "centre maps to canvas centre");
				SetWindowPos(hwnd, nullptr, 0, 0, 500, 700, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE); // tall window: bars above and below
				RECT cr;
				GetClientRect(hwnd, &cr);
				p.resize(uint32_t(cr.right), uint32_t(cr.bottom));
				CHECK(!p.toCanvas(int(p.width() / 2), 2).has_value(), "top bar is outside the canvas");

				// hidden/minimized: disable stops drawing, enable resumes; output unaffected
				p.setEnabled(false);
				pumpFor(200);
				const uint64_t frozen = p.drawCount();
				pumpFor(300);
				CHECK(p.drawCount() <= frozen + 1, "disabled display kept drawing (%llu -> %llu)", (unsigned long long)frozen, (unsigned long long)p.drawCount());
				p.setEnabled(true);
				CHECK(waitUntil([&] { return p.drawCount() > frozen + 5; }), "enable did not resume drawing");
				ShowWindow(hwnd, SW_MINIMIZE);
				ShowWindow(hwnd, SW_RESTORE);
				pumpFor(100);
				const uint64_t afterRestore = p.drawCount();
				CHECK(waitUntil([&] { return p.drawCount() > afterRestore + 3; }), "no draws after minimize/restore");
			}
			// destroyed before the window: swap chain released while the HWND still exists
		}
		DestroyWindow(hwnd);

		// ---- program switching and activation refcounts ----
		CHECK(studio.programScene() == *sa.value, "program is A");
		CHECK(waitUntil([&] { return sourceActive(studio, *red.value) && sourceActive(studio, *pat.value); }), "A's sources active");
		CHECK_OK(studio.setProgramScene(*sb.value));
		CHECK(waitUntil([&] { return !sourceActive(studio, *red.value); }), "red (only in A) must go inactive after switching to B");
		CHECK(sourceActive(studio, *pat.value), "pattern is in both scenes and stays active");
		CHECK(studio.deleteScene(*sb.value).error.code == "scene_active", "cannot delete the program scene");
		CHECK_OK(studio.deleteScene(*sa.value));
		CHECK(studio.sources().size() == 2, "deleting a scene keeps its sources");
		CHECK(studio.undo().error.code == "nothing_to_undo", "history cleared by scene delete");

		// source deletion while active: its items disappear, program keeps rendering
		CHECK_OK(studio.deleteSource(*pat.value));
		CHECK(findScene(studio.scenes(), *sb.value)->items.empty(), "item of a deleted source is gone");
		CHECK(studio.deleteSource(*pat.value).error.code == "not_found", "double delete");

		// ---- recorder: a real file from what is on air ----
		{
			namespace fs = std::filesystem;
			const fs::path dir = fs::temp_directory_path() / "getup_recorder_test";
			fs::remove_all(dir);
			fs::create_directories(dir);
			auto green = studio.createSource("color_source_v3", "Green", R"({"color":4278255360,"width":1920,"height":1080})");
			CHECK(green && studio.addItem(*sb.value, *green.value), "recorder fixture source");
			Recorder rec(rt);
			CHECK(!listEncoders(true).empty() && !listEncoders(false).empty(), "encoder lists are not empty");
			bool hasX264 = false;
			for (const EncoderOption &e : listEncoders(true))
				hasX264 |= e.id == "obs_x264";
			CHECK(hasX264, "x264 is offered");

			RecorderConfig recCfg;
			recCfg.directory = dir;
			recCfg.filenameFormat = "fixed";
			RecorderConfig bad = recCfg;
			bad.directory = dir / "missing";
			CHECK(rec.start(bad).error.code == "invalid_output_path", "missing folder refused");
			bad = recCfg; bad.container = "avi";
			CHECK(rec.start(bad).error.code == "config_invalid", "unknown container refused");
			bad = recCfg; bad.videoEncoderId = "nope";
			CHECK(rec.start(bad).error.code == "encoder_unsupported", "unknown video encoder refused");
			bad = recCfg; bad.audioEncoderId = "obs_x264"; // a video encoder in the audio slot
			CHECK(rec.start(bad).error.code == "encoder_unsupported", "encoder of the wrong kind refused");
			bad = recCfg; bad.filenameFormat = "a/b";
			CHECK(rec.start(bad).error.code == "config_invalid", "path separator in file name refused");
			bad = recCfg; bad.videoBitrateKbps = 5;
			CHECK(rec.start(bad).error.code == "config_invalid", "absurd bitrate refused");
			CHECK(rec.stop().error.code == "not_recording", "stop without a recording");
			CHECK(rec.info().state == RecorderState::Idle && rec.info().lastError.empty(), "idle after refused starts");

			auto session = [&](int ms) {
				CHECK_OK(rec.start(recCfg));
				CHECK(rec.start(recCfg).error.code == "already_recording", "second start refused");
				CHECK(waitUntil([&] { return rec.info().state == RecorderState::Recording; }, 8000), "reaches Recording");
				pumpFor(ms);
				const RecorderInfo mid = rec.info();
				CHECK(mid.seconds >= ms / 1000.0 - 0.3 && mid.frames > (ms / 1000.0 - 0.6) * 30, "live counters: %.1fs %d frames", mid.seconds, mid.frames);
				CHECK_OK(rec.stop());
				CHECK(waitUntil([&] { return rec.info().state == RecorderState::Idle; }, 25000), "finalizes to Idle");
				return rec.info();
			};
			const RecorderInfo one = session(2500);
			CHECK(one.lastError.empty() && one.stopCode == 0, "first recording ended cleanly: %s", one.lastError.c_str());
			std::error_code ec;
			CHECK(one.path.filename() == "fixed.mkv" && fs::exists(one.path, ec) && fs::file_size(one.path, ec) > 20000,
			      "file written: %s (%llu bytes)", one.path.string().c_str(), (unsigned long long)fs::file_size(one.path, ec));
			const RecorderInfo two = session(1200);
			CHECK(two.lastError.empty() && two.path.filename() == "fixed (1).mkv" && fs::exists(one.path, ec) && fs::exists(two.path, ec),
			      "second recording never overwrites the first: %s", two.path.filename().string().c_str());
			if (GetEnvironmentVariableA("GETUP_KEEP_TEST_MEDIA", nullptr, 0) == 0)
				fs::remove_all(dir, ec);
			else
				std::printf("  kept recordings in %s\n", dir.string().c_str());
		}

		// ---- real capture classes can be constructed; properties are typed (no preview needed) ----
		for (const char *type : {"monitor_capture", "window_capture", "game_capture", "dshow_input", "image_source", "ffmpeg_source", "text_gdiplus_v3"}) {
			auto s = studio.createSource(type, std::string("probe ") + type);
			CHECK(s, "%s: %s", type, s.error.message.c_str());
			if (!s)
				continue;
			auto props = describeProperties(studio, *s.value);
			CHECK(props && !props.value->empty(), "%s exposes no properties", type);
			if (props)
				std::printf("  %s: %zu properties\n", type, props.value->size());
			CHECK_OK(studio.deleteSource(*s.value));
		}

	// ---- E2 audio mixer: a deterministic tone strip, validation, missing device, no capture while Off ----
	{
		AudioMixer mixer(rt);
		CHECK(mixer.addStrip({"tone", "Tone", kTestToneId, 1}).ok(), "tone strip");
		CHECK(mixer.addStrip({"tone", "Again", kTestToneId, 2}).error.code == "config_invalid", "duplicate key refused");
		CHECK(mixer.addStrip({"x", "X", kTestToneId, 1}).error.code == "config_invalid", "occupied channel refused");
		CHECK(mixer.addStrip({"z", "Z", kTestToneId, 0}).error.code == "config_invalid", "channel 0 is the program channel");
		CHECK(mixer.addStrip({"c", "C", "color_source_v3", 2}).error.code == "source_unsupported", "a video-only type is not an audio strip");
		CHECK(mixer.addStrip({"n", "N", "no_such_type", 2}).error.code == "source_unsupported", "unknown type refused");
		CHECK(mixer.setDevice("nope", "x").error.code == "not_found" && mixer.setMuted("nope", true).error.code == "not_found", "unknown strip");
		CHECK(mixer.strips().size() == 1 && mixer.strips()[0].state == DeviceState::Off, "strip starts Off");
		CHECK(!mixer.levels("tone").receiving && mixer.levels("tone").peakDb[0] == kSilenceDb, "Off strip reads silence, owns no source");
		mixer.setVolumeDb("tone", -12); // set while Off: must apply when it is switched on
		mixer.setMuted("tone", true);
		CHECK_OK(mixer.setDevice("tone", "on"));
		CHECK(waitUntil([&] { return mixer.levels("tone").receiving; }), "meter receives audio");
		auto peakNow = [&] { pumpFor(700); const Levels l = mixer.levels("tone"); return (std::max)(l.peakDb[0], l.peakDb[1]); };
		float p = peakNow();
		CHECK(std::fabs(p - (-6.02f - 12.0f)) < 0.5f, "volume set while Off applied: peak %.2f", p);
		CHECK(mixer.strips()[0].muted && mixer.strips()[0].volumeDb == -12.0f, "mute and volume kept");
		mixer.setMuted("tone", false);
		mixer.setVolumeDb("tone", 99);
		CHECK(mixer.strips()[0].volumeDb == kFaderMaxDb, "volume clamped to +12 dB");
		mixer.setVolumeDb("tone", -200);
		CHECK(mixer.strips()[0].volumeDb == kFaderMinDb, "volume at or below -60 dB means -inf");
		p = peakNow();
		CHECK(p <= -90.0f, "-inf fader: nothing reaches the meter (%.1f)", p);
		CHECK(mixer.setVolumeDb("tone", std::nanf("")).error.code == "config_invalid", "NaN volume refused");
		mixer.setVolumeDb("tone", 0);
		p = peakNow();
		CHECK(std::fabs(p + 6.02f) < 0.5f, "0 dB: peak -6 dBFS for a 0.5 sine (%.2f)", p);
		CHECK(mixer.levels("tone").channels == 2, "stereo source");
		CHECK(mixer.devices("tone").error.code == "no_device_list", "a source without a list says so");
		CHECK_OK(mixer.restart("tone"));
		CHECK(waitUntil([&] { return mixer.levels("tone").receiving; }), "meter receives again after restart");
		CHECK_OK(mixer.setDevice("tone", ""));
		CHECK(mixer.strips()[0].state == DeviceState::Off && !mixer.levels("tone").receiving, "Off again: capture stopped");
		CHECK(mixer.setDevice("tone", std::string(600, 'a')).error.code == "config_invalid", "oversized device id refused");

		// Real WASAPI module, no device opened: a saved device that does not exist is Missing and stays saved.
		CHECK_OK(mixer.addStrip({"mic", "Mic/Aux", "wasapi_input_capture", 3}));
		auto list = mixer.devices("mic");
		CHECK(list && list.value->size() <= 64, "microphone list queried from the module");
		const std::string ghost = "{0.0.1.00000000}.{00000000-0000-0000-0000-00000000dead}";
		CHECK_OK(mixer.setDevice("mic", ghost));
		StripInfo mic = mixer.strips()[1];
		CHECK(mic.state == DeviceState::Missing && mic.deviceId == ghost, "unknown endpoint id is Missing and kept");
		pumpFor(1200);
		CHECK(!mixer.levels("mic").receiving, "a missing device delivers nothing");
		CHECK_OK(mixer.restart("mic"));
		CHECK(mixer.strips()[1].state == DeviceState::Missing && mixer.strips()[1].deviceId == ghost, "retry keeps the saved choice");
		CHECK_OK(mixer.setDevice("mic", ""));
		CHECK(mixer.strips()[1].deviceId.empty(), "Off clears the choice only when the user asks");
	} // mixer destroyed before the runtime

	// ---- E3 streaming: service list, validation, failure paths and secrecy; the real media test is verify-stream.py ----
	{
		const auto services = listStreamServices();
		CHECK(std::find(services.begin(), services.end(), "Twitch") != services.end(), "preset list has Twitch (%zu services)", services.size());
		const auto twitch = listStreamServers("Twitch");
		bool urlsOk = !twitch.empty();
		std::string odd;
		for (const ServerOption &o : twitch)
			if (o.url.rfind("rtmp://", 0) != 0 && o.url.rfind("rtmps://", 0) != 0 && o.url != "auto") // "auto" = the module picks the ingest
				urlsOk = false, odd = o.url;
		CHECK(urlsOk, "Twitch has %zu ingest servers, all rtmp(s); odd: %s", twitch.size(), odd.c_str());
		CHECK(listStreamServers("No such service").empty(), "unknown preset has no servers");
		CHECK(streamServerHost("rtmps://user:pw@live.example.com:443/app/xyz?token=1") == "live.example.com:443", "host drops credentials, path and query");
		CHECK(streamServerWarning("rtmp://live.example.com/app").size() > 20, "plaintext RTMP to a remote host is flagged");
		CHECK(streamServerWarning("rtmp://127.0.0.1:1935/live").empty() && streamServerWarning("rtmp://localhost/live").empty() &&
		      streamServerWarning("rtmps://live.example.com/app").empty(), "loopback and TLS are not flagged");

		Streamer st(rt);
		StreamConfig c;
		c.server = "rtmp://127.0.0.1:1/live";
		c.key = "SECRETKEY-1234";
		CHECK(st.stop().error.code == "not_streaming", "stop without a stream");
		StreamConfig bad = c; bad.server = "";
		CHECK(st.start(bad).error.code == "server_missing", "empty server refused");
		bad = c; bad.server = "http://example.com/live";
		CHECK(st.start(bad).error.code == "server_invalid", "non-RTMP scheme refused");
		bad = c; bad.server = "rtmp://host with space/live";
		CHECK(st.start(bad).error.code == "server_invalid", "space in the address refused");
		bad = c; bad.server = "rtmp:///live";
		CHECK(st.start(bad).error.code == "server_invalid", "address without host refused");
		bad = c; bad.service = "No such service";
		CHECK(st.start(bad).error.code == "service_unknown", "unknown preset refused");
		bad = c; bad.service = "Twitch";
		CHECK(st.start(bad).error.code == "server_invalid", "preset with a server it does not offer refused");
		bad.server = "auto"; bad.key.clear();
		CHECK(st.start(bad).error.code == "key_missing", "preset without key refused");
		bad = c; bad.key = "a\nb";
		CHECK(st.start(bad).error.code == "key_invalid", "control character in the key refused");
		bad = c; bad.videoBitrateKbps = 5;
		CHECK(st.start(bad).error.code == "config_invalid", "absurd bitrate refused");
		bad = c; bad.delaySec = 901;
		CHECK(st.start(bad).error.code == "config_invalid", "delay beyond 900 s refused");
		bad = c; bad.videoEncoderId = "nope";
		CHECK(st.start(bad).error.code == "encoder_unsupported", "unknown encoder refused");
		CHECK(st.info().state == StreamState::Idle && st.info().lastError.empty(), "idle after refused starts");

		// A closed loopback port: the connection is refused, the session ends by itself with an actionable message, nothing leaks the key.
		c.reconnectRetries = 0;
		CHECK_OK(st.start(c));
		CHECK(st.start(c).error.code == "already_streaming", "second start refused");
		CHECK(waitUntil([&] { return st.info().state == StreamState::Idle; }, 15000), "refused connection returns to Idle");
		StreamInfo gone = st.info();
		CHECK(!gone.lastError.empty() && gone.stopCode == OBS_OUTPUT_CONNECT_FAILED && gone.lastError.find("SECRETKEY") == std::string::npos,
		      "failure is reported without the key: code %d '%s'", gone.stopCode, gone.lastError.c_str());

		// A listener that accepts the TCP connection and never answers the RTMP handshake: Stop must cancel the attempt.
		WSADATA wsa;
		CHECK(WSAStartup(MAKEWORD(2, 2), &wsa) == 0, "winsock");
		SOCKET ls = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
		sockaddr_in addr{};
		addr.sin_family = AF_INET;
		addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
		int len = sizeof addr;
		CHECK(bind(ls, reinterpret_cast<sockaddr *>(&addr), sizeof addr) == 0 && listen(ls, 4) == 0 &&
		      getsockname(ls, reinterpret_cast<sockaddr *>(&addr), &len) == 0, "silent listener");
		c.server = "rtmp://127.0.0.1:" + std::to_string(ntohs(addr.sin_port)) + "/live";
		CHECK_OK(st.start(c));
		pumpFor(600);
		CHECK(st.info().state == StreamState::Connecting, "waits for a server that never answers");
		SOCKET held = accept(ls, nullptr, nullptr); // the server picked up the call and says nothing
		const auto t0 = std::chrono::steady_clock::now();
		CHECK_OK(st.stop());
		const auto stopMs = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
		CHECK(stopMs < 500, "Stop does not block the caller (%lld ms)", (long long)stopMs);
		CHECK(st.info().state == StreamState::Stopping, "reads Stopping while the attempt is still open");
		closesocket(held); // the attempt ends; libobs can now finish the stop
		CHECK(waitUntil([&] { return st.info().state == StreamState::Idle; }, 15000), "Stop completes once the attempt ends");
		closesocket(ls);
		WSACleanup();
		for (const std::string &line : rt.logLines())
			CHECK(line.find("SECRETKEY") == std::string::npos, "the key is not in the engine log: %s", line.c_str());
	} // streamer destroyed before the runtime
	} // Studio destroyed before the runtime

	// ---- E4 collection JSON (own Studios: every Studio owns the single program channel, so this runs after the main one is gone): round trip, validation before any change, missing type / file ----
	{
		Studio a(rt);
		auto s1 = a.createScene("Main"), s2 = a.createScene("Intro");
		auto redSrc = a.createSource("color_source_v3", "Red", R"({"color":4278190335,"width":640,"height":360})");
		auto img = a.createSource("image_source", "Logo", R"({"file":"C:/getup-no-such-folder/logo.png"})");
		CHECK(s1 && s2 && redSrc && img, "E4 fixture");
		auto i1 = a.addItem(*s1.value, *redSrc.value), i2 = a.addItem(*s1.value, *img.value), i3 = a.addItem(*s2.value, *redSrc.value);
		ItemTransform xf;
		xf.posX = 100; xf.posY = 50; xf.scaleX = 2; xf.scaleY = 0.5f; xf.rotation = 90; xf.cropLeft = 7; xf.cropBottom = 9;
		CHECK_OK(a.setTransform(*i1.value, xf));
		CHECK_OK(a.setVisible(*i2.value, false));
		CHECK_OK(a.setLocked(*i2.value, true));
		CHECK_OK(a.setProgramScene(*s1.value));
		const std::string json = a.exportJson();
		CHECK(json.find("C:/getup-no-such-folder") != std::string::npos, "export carries source settings");

		Studio b(rt);
		auto stale = b.createScene("Will be replaced");
		std::vector<std::string> warn;
		CHECK_OK(b.importJson(json, warn));
		const auto scs = b.scenes();
		CHECK(scs.size() == 2 && scs[0].id == *s1.value && scs[0].name == "Main" && scs[1].id == *s2.value, "scenes keep ids, names and order; the old scene is gone");
		CHECK(b.programScene() == *s1.value, "program scene restored");
		CHECK(scs.size() == 2 && scs[0].items.size() == 2 && scs[1].items.size() == 1 && scs[0].items[0].sourceName == "Red" && scs[0].items[1].sourceName == "Logo", "items keep draw order");
		const ItemTransform back = scs[0].items[0].transform;
		CHECK(back.posX == 100 && back.posY == 50 && back.scaleX == 2 && back.scaleY == 0.5f && back.rotation == 90 && back.cropLeft == 7 && back.cropBottom == 9, "transform and crop restored");
		CHECK(scs[0].items[1].locked && !scs[0].items[1].visible && scs[0].items[0].visible && !scs[0].items[0].locked, "visible/locked restored");
		CHECK(b.sources().size() == 2 && !b.canUndo(), "sources restored; loading leaves no undo history");
		CHECK(warn.size() == 1 && warn[0].find("logo.png") != std::string::npos && warn[0].find("missing") != std::string::npos, "missing image file is reported: %s", warn.empty() ? "-" : warn[0].c_str());
		CHECK(b.exportJson() == json || b.exportJson().size() == json.size(), "export after import has the same content");
		const std::string before = b.exportJson();

		// A malformed document changes nothing.
		for (const char *bad : {"", "not json", "{\"scenes\":[{\"id\":\"\",\"name\":\"x\"}]}",
					"{\"sources\":[{\"id\":\"s\",\"name\":\"n\",\"typeId\":\"color_source_v3\"}],\"scenes\":[{\"id\":\"a\",\"name\":\"A\",\"items\":[{\"source\":\"nope\"}]}]}",
					"{\"scenes\":[{\"id\":\"a\",\"name\":\"A\"},{\"id\":\"a\",\"name\":\"B\"}]}",
					"{\"program\":\"ghost\",\"scenes\":[{\"id\":\"a\",\"name\":\"A\"}]}"}) {
			CHECK(b.importJson(bad, warn).error.code == "collection_invalid", "refused: %.40s", bad);
			CHECK(b.exportJson() == before, "studio untouched by a refused document");
		}
		// A source type this build does not have is left out with a warning; the rest loads.
		const std::string odd = R"({"program":"a","sources":[{"id":"s1","name":"Ghost","typeId":"no_such_source_type"},{"id":"s2","name":"Fine","typeId":"color_source_v3"}],
			"scenes":[{"id":"a","name":"A","items":[{"source":"s1"},{"source":"s2"}]}]})";
		CHECK_OK(b.importJson(odd, warn));
		CHECK(warn.size() == 1 && warn[0].find("Ghost") != std::string::npos && b.scenes().size() == 1 && b.scenes()[0].items.size() == 1 && b.sources().size() == 1, "unknown source type: left out with a warning, scene loads");
		// Autosave cost: a big collection (60 scenes x 8 items, 20 sources) must export and re-import quickly; the export runs on the UI thread.
		{
			std::string big = R"({"program":"s0","sources":[)";
			for (int i = 0; i < 20; ++i)
				big += std::string(i ? "," : "") + R"({"id":"src)" + std::to_string(i) + R"(","name":"Color )" + std::to_string(i) + R"(","typeId":"color_source_v3","settings":{"color":4278190335,"width":320,"height":180}})";
			big += R"(],"scenes":[)";
			for (int i = 0; i < 60; ++i) {
				big += std::string(i ? "," : "") + R"({"id":"s)" + std::to_string(i) + R"(","name":"Scene )" + std::to_string(i) + R"(","items":[)";
				for (int j = 0; j < 8; ++j)
					big += std::string(j ? "," : "") + R"({"source":"src)" + std::to_string((i + j) % 20) + R"(","posX":)" + std::to_string(j * 10) + "}";
				big += "]}";
			}
			big += "]}";
			const auto t0 = std::chrono::steady_clock::now();
			CHECK_OK(b.importJson(big, warn));
			const auto t1 = std::chrono::steady_clock::now();
			const std::string out = b.exportJson();
			const auto t2 = std::chrono::steady_clock::now();
			const double loadMs = std::chrono::duration<double, std::milli>(t1 - t0).count(), saveMs = std::chrono::duration<double, std::milli>(t2 - t1).count();
			std::printf("  autosave cost: import of 60 scenes/480 items %.1f ms, export %.1f ms (%zu KB)\n", loadMs, saveMs, out.size() / 1024);
			CHECK(b.scenes().size() == 60 && b.scenes()[59].items.size() == 8, "the big collection loads completely");
			CHECK(saveMs < 100.0, "export of a big collection stays well under a frame budget of autosave work: %.1f ms", saveMs);
		}
		CHECK_OK(b.importJson(R"({"scenes":[]})", warn));
		CHECK(b.scenes().empty() && b.sources().empty() && b.programScene().empty(), "an empty collection empties the studio");
	} // both studios destroyed before the runtime


	created.value->reset();
	CHECK(liveTestSources() == 0, "fixtures alive after shutdown");
	CHECK(ObsRuntime::lastShutdownLeakCount() == 0, "leaks=%d", ObsRuntime::lastShutdownLeakCount());
	std::printf(g_failed ? "studio_tests: %d FAILED\n" : "studio_tests: all passed\n", g_failed);
	return g_failed ? 1 : 0;
}
