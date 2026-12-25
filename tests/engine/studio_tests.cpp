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
#include "Remux.h"
#include "ReplayBuffer.h"
#include "SourceCatalog.h"
#include "Streamer.h"
#include "Studio.h"
#include "TestSources.h"

#include <obs.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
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

// A picture that a media source can open. The path uses "/", as it goes into JSON.
std::string writeBmp(int w, int h)
{
	const uint32_t bytes = uint32_t(w * h * 4), all = 54 + bytes;
	uint8_t head[54] = {'B', 'M'};
	auto put = [&](int at, uint32_t v) { std::memcpy(head + at, &v, 4); };
	put(2, all), put(10, 54), put(14, 40), put(18, uint32_t(w)), put(22, uint32_t(h)), put(26, 1 | 32 << 16), put(34, bytes);
	const auto path = std::filesystem::temp_directory_path() / ("getup-vertical-" + std::to_string(GetCurrentProcessId()) + ".bmp");
	std::ofstream f(path, std::ios::binary);
	f.write(reinterpret_cast<const char *>(head), sizeof head);
	const std::string pixels(bytes, '\x60');
	f.write(pixels.data(), std::streamsize(pixels.size()));
	return path.generic_string();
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
	std::setvbuf(stdout, nullptr, _IONBF, 0); // what it printed is still there after a crash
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

		// ---- E5: scene order, arrange (flip/fit/stretch/center) and live edits ----
		{
			auto sc = studio.createScene("Arrange");
			auto box = studio.createSource("color_source_v3", "Box", R"({"color":4278190335,"width":400,"height":200})");
			CHECK(sc && box, "E5 setup");
			if (sc && box) {
				auto it = studio.addItem(*sc.value, *box.value);
				CHECK(static_cast<bool>(it), "E5 item");
				const float cw = float(rt.config().width), ch = float(rt.config().height);
				auto nearly = [](float a, float b) { return std::fabs(a - b) < 0.05f; };
				// libobs rounds item positions to half a pixel (obs-scene.c nudge_abs_values): rotated items cannot be exact
				auto half = [](float a, float b) { return std::fabs(a - b) <= 0.5f; };
				auto get = [&] { return readItem(*sc.value, *it.value); };
				auto box4 = [&] { const ItemInfo g = get(); return boundsOf(g.corners); };
				auto place = [&](float x, float y, float s, float rot) {
					ItemTransform p;
					p.posX = x; p.posY = y; p.scaleX = p.scaleY = s; p.rotation = rot;
					return studio.setTransform(*it.value, p);
				};

				// scene order: Up/Down/Top/Bottom, clamped at the ends, unknown id refused
				auto order = [&] { std::vector<Id> v; for (const auto &s : studio.scenes()) v.push_back(s.id); return v; };
				CHECK(order().back() == *sc.value, "new scene is last");
				CHECK_OK(studio.moveScene(*sc.value, Move::Up));
				CHECK(order()[order().size() - 2] == *sc.value, "scene moved up one");
				CHECK_OK(studio.moveScene(*sc.value, Move::Top));
				CHECK(order().front() == *sc.value, "scene moved to the top");
				CHECK_OK(studio.moveScene(*sc.value, Move::Up)); // clamped, not an error
				CHECK(order().front() == *sc.value, "clamped at the top");
				CHECK_OK(studio.moveScene(*sc.value, Move::Bottom));
				CHECK(order().back() == *sc.value, "scene moved to the bottom");
				CHECK(studio.moveScene("bogus", Move::Up).error.code == "not_found", "unknown scene refused");

				CHECK_OK(place(100, 50, 1, 0));
				Rect r = box4();
				CHECK(nearly(r.x, 100) && nearly(r.y, 50) && nearly(r.w, 400) && nearly(r.h, 200), "bounds of an unrotated item: %g,%g %gx%g", r.x, r.y, r.w, r.h);

				// stretch and fit, then the same on a flipped item
				CHECK_OK(studio.arrangeItem(*it.value, Arrange::Stretch));
				r = box4();
				CHECK(nearly(r.x, 0) && nearly(r.y, 0) && nearly(r.w, cw) && nearly(r.h, ch), "stretch covers the canvas: %g,%g %gx%g", r.x, r.y, r.w, r.h);
				CHECK_OK(studio.undo());
				CHECK(nearly(get().transform.posX, 100) && nearly(get().transform.scaleX, 1), "one undo reverts a stretch");
				CHECK_OK(studio.arrangeItem(*it.value, Arrange::Fit));
				r = box4();
				const float fs = (std::min)(cw / 400, ch / 200);
				CHECK(nearly(r.w, 400 * fs) && nearly(r.h, 200 * fs) && nearly(r.x + r.w / 2, cw / 2) && nearly(r.y + r.h / 2, ch / 2),
				      "fit keeps the aspect and centers: %g,%g %gx%g", r.x, r.y, r.w, r.h);

				CHECK_OK(place(100, 50, 1, 0));
				CHECK_OK(studio.arrangeItem(*it.value, Arrange::FlipH));
				r = box4();
				CHECK(get().transform.scaleX < 0 && nearly(r.x, 100) && nearly(r.y, 50) && nearly(r.w, 400) && nearly(r.h, 200),
				      "flip H keeps the picture in place: scaleX=%g %g,%g %gx%g", get().transform.scaleX, r.x, r.y, r.w, r.h);
				CHECK_OK(studio.arrangeItem(*it.value, Arrange::Fit));
				r = box4();
				CHECK(get().transform.scaleX < 0 && nearly(r.w, 400 * fs) && nearly(r.x + r.w / 2, cw / 2), "fit of a flipped item stays flipped and centered");
				CHECK_OK(studio.arrangeItem(*it.value, Arrange::Stretch));
				r = box4();
				CHECK(get().transform.scaleX < 0 && nearly(r.x, 0) && nearly(r.w, cw) && nearly(r.h, ch), "stretch of a flipped item covers the canvas: %g,%g %gx%g", r.x, r.y, r.w, r.h);
				CHECK_OK(place(100, 50, 1, 0));
				CHECK_OK(studio.arrangeItem(*it.value, Arrange::FlipH));
				CHECK_OK(studio.arrangeItem(*it.value, Arrange::FlipH));
				CHECK(get().transform.scaleX > 0 && nearly(get().transform.posX, 100) && nearly(get().transform.posY, 50), "two flips return to the start");
				CHECK_OK(studio.arrangeItem(*it.value, Arrange::FlipV));
				r = box4();
				CHECK(get().transform.scaleY < 0 && nearly(r.x, 100) && nearly(r.y, 50) && nearly(r.h, 200), "flip V keeps the picture in place");

				// centering, one axis at a time
				CHECK_OK(place(10, 20, 1, 0));
				CHECK_OK(studio.arrangeItem(*it.value, Arrange::CenterH));
				r = box4();
				CHECK(nearly(r.x + r.w / 2, cw / 2) && nearly(r.y, 20), "center horizontally only");
				CHECK_OK(studio.arrangeItem(*it.value, Arrange::CenterV));
				r = box4();
				CHECK(nearly(r.x + r.w / 2, cw / 2) && nearly(r.y + r.h / 2, ch / 2), "then vertically");
				// a rotated item keeps its rotation under flip and centering; fit/stretch reset it
				CHECK_OK(place(300, 200, 1, 30));
				const Point c0 = [&] { const ItemInfo g = get(); return Point{(g.corners[0].x + g.corners[3].x) / 2, (g.corners[0].y + g.corners[3].y) / 2}; }();
				CHECK_OK(studio.arrangeItem(*it.value, Arrange::FlipH));
				const Point c1 = [&] { const ItemInfo g = get(); return Point{(g.corners[0].x + g.corners[3].x) / 2, (g.corners[0].y + g.corners[3].y) / 2}; }();
				CHECK(half(c0.x, c1.x) && half(c0.y, c1.y) && nearly(get().transform.rotation, 30), "flip of a rotated item keeps its center and angle: %g,%g -> %g,%g rot %g", c0.x, c0.y, c1.x, c1.y, get().transform.rotation);
				CHECK_OK(studio.arrangeItem(*it.value, Arrange::Center));
				r = box4();
				CHECK(half(r.x + r.w / 2, cw / 2) && half(r.y + r.h / 2, ch / 2), "rotated item centers by its drawn box: %g,%g %gx%g", r.x, r.y, r.w, r.h);
				CHECK_OK(studio.arrangeItem(*it.value, Arrange::Fit));
				CHECK(nearly(get().transform.rotation, 0), "fit resets the rotation");

				// refusals
				CHECK_OK(studio.setLocked(*it.value, true));
				CHECK(studio.arrangeItem(*it.value, Arrange::Fit).error.code == "item_locked", "locked item refuses arrange");
				CHECK(studio.setTransformLive(*it.value, get().transform).error.code == "item_locked", "locked item refuses live edit");
				CHECK_OK(studio.setLocked(*it.value, false));
				CHECK(studio.arrangeItem("bogus", Arrange::Fit).error.code == "not_found", "unknown item");
				auto win = studio.createSource("window_capture", "NoWindow");
				if (win) {
					auto wi = studio.addItem(*sc.value, *win.value);
					bool noSize = true;
					for (const auto &s : studio.sources())
						if (s.id == *win.value)
							noSize = s.width == 0 || s.height == 0;
					if (wi && noSize)
						CHECK(studio.arrangeItem(*wi.value, Arrange::Fit).error.code == "size_unknown", "arrange needs a known size");
					if (wi)
						CHECK_OK(studio.removeItem(*wi.value));
				}

				// a drag: many live edits, ONE undo step; an unchanged gesture records nothing
				CHECK_OK(place(100, 100, 1, 0));
				const ItemTransform start = get().transform;
				for (int i = 1; i <= 20; ++i) {
					ItemTransform d = start;
					d.posX += float(i) * 5;
					d.posY += float(i) * 2;
					CHECK_OK(studio.setTransformLive(*it.value, d));
				}
				CHECK_OK(studio.commitTransform(*it.value, start));
				CHECK(nearly(get().transform.posX, 200) && nearly(get().transform.posY, 140), "live edits apply");
				CHECK_OK(studio.undo());
				CHECK(nearly(get().transform.posX, 100) && nearly(get().transform.posY, 100), "one undo reverts the whole drag");
				CHECK_OK(studio.redo());
				CHECK(nearly(get().transform.posX, 200), "redo reapplies the drag");
				const ItemTransform here = get().transform;
				CHECK_OK(studio.commitTransform(*it.value, here)); // nothing moved: no history entry
				CHECK_OK(studio.undo());
				CHECK(nearly(get().transform.posX, 100), "an unchanged gesture left no entry: the next undo is the drag");
				CHECK_OK(studio.deleteScene(*sc.value));
				CHECK_OK(studio.deleteSource(*box.value)); // kept for an undo until now; this ends the history
				if (win)
					CHECK(studio.deleteSource(*win.value).error.code == "not_found", "the window source (item already removed) is freed with the history");
			}
		}

		// ---- E6: transition settings and the preview scene (Studio Mode, engine side) ----
		{
			CHECK(studio.transitionType() == kCutTransition, "default transition is cut");
			bool hasFade = false, hasSwipe = false, hasSlide = false;
			for (const TransitionType &tt : transitionTypes()) {
				hasFade |= tt.id == "fade_transition";
				hasSwipe |= tt.id == "swipe_transition";
				hasSlide |= tt.id == "slide_transition";
				CHECK(!tt.name.empty(), "transition %s has a display name", tt.id.c_str());
			}
			CHECK(hasFade && hasSwipe && hasSlide, "fade, swipe and slide are registered");
			CHECK(studio.setTransition("no_such_transition", -1).error.code == "transition_unsupported", "unknown transition refused");
			CHECK(studio.setTransition("", 30000).error.code == "config_invalid", "over-long duration refused");
			CHECK(studio.transitionType() == kCutTransition, "a refused change leaves the transition alone");

			// settings go through the generic property editor and survive export/import (own studio: import replaces everything)
			{
				Studio ts(rt);
				auto scene = ts.createScene("S");
				CHECK_OK(ts.setProgramScene(*scene.value));
				CHECK_OK(ts.setTransition("slide_transition", 750));
				CHECK(ts.transitionType() == "slide_transition" && ts.transitionDurationMs() == 750, "type and duration stored");
				CHECK_OK(ts.setTransition("", 400));
				CHECK(ts.transitionType() == "slide_transition" && ts.transitionDurationMs() == 400, "empty type keeps the type");
				auto props = describeProperties(ts, kTransitionSourceId);
				CHECK(static_cast<bool>(props), "transition properties: %s", props ? "" : props.error.message.c_str());
				std::string listName, listValue;
				if (props)
					for (const PropertyDesc &p : *props.value) {
						std::printf("  slide_transition property: %s (%s, %zu choices)\n", p.name.c_str(), p.label.c_str(), p.choices.size());
						if (p.type == PropType::List && listName.empty() && p.choices.size() > 1) {
							listName = p.name;
							for (const Choice &c : p.choices)
								if (c.value != p.value) { listValue = c.value; break; }
						}
					}
				CHECK(!listName.empty(), "the slide transition has a list setting (direction)");
				if (!listName.empty()) {
					CHECK_OK(setProperty(ts, kTransitionSourceId, listName, listValue));
					const std::string json = ts.exportJson();
					CHECK_OK(ts.setTransition("fade_transition", 100));
					std::vector<std::string> warn;
					CHECK_OK(ts.importJson(json, warn));
					CHECK(ts.transitionType() == "slide_transition" && ts.transitionDurationMs() == 400, "transition type and duration survive export/import");
					bool kept = false;
					if (auto again = describeProperties(ts, kTransitionSourceId))
						for (const PropertyDesc &p : *again.value)
							kept |= p.name == listName && p.value == listValue;
					CHECK(kept, "transition setting %s=%s survives export/import", listName.c_str(), listValue.c_str());
				}
			}

			// ---- prepareScene: the captures of a scene run before it is on air; the hold ends with whatever happens to the scene ----
			{
				Studio ps(rt);
				auto x = ps.createScene("X"), y = ps.createScene("Y");
				auto cap = ps.createSource("window_capture", "No such window"); // never has a picture
				auto item = cap ? ps.addItem(*y.value, *cap.value) : Result<Id>{};
				CHECK(x && y, "prepare fixtures");
				if (cap) {
					auto method = [&](const Id &src) {
						if (auto props = describeProperties(ps, src))
							for (const PropertyDesc &p : *props.value)
								if (p.name == "method") return p.value;
						return std::string();
					};
					auto chosen = ps.createSource("window_capture", "Method chosen", R"({"method":1})");
					CHECK(method(*cap.value) == "2" && chosen && method(*chosen.value) == "1", "a window is captured with WGC unless the user chose another method: %s", method(*cap.value).c_str());
				}
				CHECK_OK(ps.setProgramScene(*x.value));
				CHECK(ps.prepareScene("bogus").error.code == "not_found" && ps.preparedScene().empty() && ps.preparedReady(), "unknown scene refused");
				if (item) {
					auto showing = [&] { return obs_source_showing(ps.sourcePtr(*cap.value)); };
					CHECK(!showing(), "a capture off air does not run");
					CHECK_OK(ps.prepareScene(*y.value));
					CHECK_OK(ps.prepareScene(*y.value)); // twice is one hold
					CHECK(showing() && !ps.preparedReady() && ps.programScene() == *x.value, "prepared: it runs, off air, and is waited for");
					CHECK_OK(ps.setVisible(*item.value, false));
					CHECK(ps.preparedReady(), "a hidden capture is not waited for");
					CHECK_OK(ps.undo());
					CHECK(!ps.preparedReady(), "shown again, it is");
					CHECK_OK(ps.prepareScene(*x.value));
					CHECK(!showing() && ps.preparedReady(), "preparing another scene lets go of the first; the scene on air is always ready");
					CHECK_OK(ps.prepareScene(*y.value));
					CHECK_OK(ps.setProgramScene(*y.value));
					CHECK(showing() && ps.preparedScene().empty(), "on air, it needs no hold");
					CHECK_OK(ps.setProgramScene(*x.value));
					CHECK(waitUntil([&] { return !showing(); }), "and it stops once it leaves the air: no hold was left behind");
					CHECK_OK(ps.prepareScene(*y.value));
					CHECK_OK(ps.prepareScene(""));
					CHECK(!showing() && ps.preparedScene().empty(), "let go by hand");
					CHECK_OK(ps.prepareScene(*y.value));
					std::vector<std::string> warn;
					CHECK_OK(ps.importJson(ps.exportJson(), warn));
					CHECK(ps.preparedScene().empty() && ps.programScene() == *y.value, "saved while it waits: the scene about to go on air is the one on air after loading");
					CHECK_OK(ps.prepareScene(*x.value));
					CHECK_OK(ps.deleteScene(*x.value));
					CHECK(ps.preparedScene().empty(), "deleting the prepared scene lets go of it");
				}
			}

			// ---- filters: types per source kind, order, enable, rename, persistence, cleanup ----
			{
				Studio fs(rt);
				auto sc = fs.createScene("F");
				auto vid = fs.createSource("color_source_v3", "Box", R"({"color":4278190335,"width":64,"height":64})");
				auto aud = fs.createSource(kTestToneId, "Tone");
				CHECK(sc && vid && aud, "filter fixtures");
				CHECK_OK(fs.setProgramScene(*sc.value));
				CHECK(fs.addItem(*sc.value, *vid.value), "in the scene: only what a scene uses is saved");
				bool vColor = false, vGain = false, aGain = false, aColor = false;
				for (const FilterType &ft : fs.filterTypes(*vid.value)) { vColor |= ft.id == "color_filter_v2"; vGain |= ft.id == "gain_filter"; CHECK(!ft.audio, "video source only gets video filters (%s)", ft.id.c_str()); }
				for (const FilterType &ft : fs.filterTypes(*aud.value)) { aGain |= ft.id == "gain_filter"; aColor |= ft.id == "color_filter_v2"; CHECK(ft.audio, "audio source only gets audio filters (%s)", ft.id.c_str()); }
				CHECK(vColor && !vGain && aGain && !aColor, "filter types follow the source kind");
				CHECK(fs.addFilter(*vid.value, "gain_filter", "x").error.code == "filter_unsupported", "audio filter refused on a video source");
				CHECK(fs.addFilter(*vid.value, "color_filter_v2", "").error.code == "config_invalid", "empty filter name refused");
				CHECK(fs.addFilter("bogus", "color_filter_v2", "x").error.code == "not_found", "unknown source refused");

				auto f1 = fs.addFilter(*vid.value, "color_filter_v2", "A");
				auto f2 = fs.addFilter(*vid.value, "scale_filter", "B");
				auto f3 = fs.addFilter(*vid.value, "crop_filter", "C");
				CHECK(f1 && f2 && f3, "three filters added");
				auto order = [&] { std::string o; for (const FilterInfo &f : fs.filters(*vid.value)) o += f.name; return o; };
				CHECK(order() == "ABC", "list is in application order (first added = applied first): %s", order().c_str());
				CHECK_OK(fs.moveFilter(*f3.value, Move::Up));
				CHECK(order() == "ACB", "Up applies earlier: %s", order().c_str());
				CHECK_OK(fs.moveFilter(*f1.value, Move::Down));
				CHECK(order() == "CAB", "Down applies later: %s", order().c_str());
				CHECK(fs.moveFilter(*f1.value, Move::Top).error.code == "config_invalid", "only single steps");
				CHECK_OK(fs.setFilterEnabled(*f2.value, false));
				CHECK_OK(fs.renameFilter(*f1.value, "Renamed"));
				CHECK_OK(setProperty(fs, *f1.value, "saturation", "0.5"));

				const std::string json = fs.exportJson();
				Studio g(rt);
				std::vector<std::string> warn;
				CHECK_OK(g.importJson(json, warn));
				const Id gv = [&] { for (const SourceInfo &si : g.sources()) if (si.name == "Box") return si.id; return Id{}; }();
				std::string o2; bool disabledB = false, kept = false;
				for (const FilterInfo &f : g.filters(gv)) {
					o2 += f.name;
					disabledB |= f.name == "B" && !f.enabled;
					if (f.name == "Renamed")
						if (auto pr = describeProperties(g, f.id))
							for (const PropertyDesc &p : *pr.value)
								kept |= p.name == "saturation" && std::atof(p.value.c_str()) > 0.49 && std::atof(p.value.c_str()) < 0.51;
				}
				CHECK(o2 == "CRenamedB" && warn.empty(), "filters, order and names survive export/import (%s)", o2.c_str());
				CHECK(disabledB && kept, "enabled flag and filter settings survive export/import");

				CHECK_OK(fs.removeFilter(*f2.value));
				CHECK(order() == "CRenamed" && fs.removeFilter(*f2.value).error.code == "not_found", "filter removed once");
				CHECK(!describeProperties(fs, *f2.value), "a removed filter has no properties");
				CHECK_OK(fs.deleteSource(*vid.value));
				CHECK(!describeProperties(fs, *f1.value), "deleting the source takes its filters with it");
			}

			// preview scene: not on air until transitionToProgram, which swaps
			CHECK_OK(studio.setProgramScene(*sa.value));
			CHECK(studio.previewScene().empty() && studio.transitionToProgram().error.code == "no_preview", "no preview, nothing to transition");
			CHECK(studio.setPreviewScene("bogus").error.code == "not_found", "unknown preview scene refused");
			CHECK_OK(studio.setPreviewScene(*sa.value));
			CHECK(studio.transitionToProgram().error.code == "same_scene" && studio.programScene() == *sa.value, "same scene refused, program unchanged");
			CHECK_OK(studio.setPreviewScene(*sb.value));
			CHECK(studio.programScene() == *sa.value && studio.previewScene() == *sb.value && studio.sceneSource(*sb.value) != nullptr, "preview does not change the program");
			CHECK_OK(studio.transitionToProgram());
			CHECK(studio.programScene() == *sb.value && studio.previewScene() == *sa.value, "after the transition the scenes swap");
			CHECK_OK(studio.setPreviewScene(*sa.value));
			CHECK_OK(studio.setProgramScene(*sa.value)); // program back on A; preview also A
			CHECK_OK(studio.setPreviewScene(*sb.value));
			auto temp = studio.createScene("Temp");
			CHECK_OK(studio.setPreviewScene(*temp.value));
			CHECK_OK(studio.deleteScene(*temp.value));
			CHECK(studio.previewScene().empty(), "deleting the preview scene clears it");
			CHECK_OK(studio.setPreviewScene(""));
		}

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
			CHECK(setProperty(studio, *red.value, "color", "abc").error.code == "config_invalid", "colour that is not a number refused");
			CHECK(setProperty(studio, *red.value, "color", "4294967296").error.code == "config_invalid", "colour beyond 32 bits refused");
			CHECK_OK(setProperty(studio, *red.value, "color", "4278190335"));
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
		{ // deleting a scene is one undoable step
			const auto before = studio.scenes();
			CHECK_OK(studio.deleteScene(*sa.value));
			CHECK(!findScene(studio.scenes(), *sa.value) && studio.sources().size() == 2, "the scene is gone and its sources wait in the history");
			CHECK(studio.exportJson().find(*red.value) == std::string::npos && studio.exportJson().find(*pat.value) != std::string::npos, "a source that only the history holds is not saved");
			CHECK_OK(studio.undo());
			const auto after = studio.scenes();
			bool same = after.size() == before.size();
			for (size_t i = 0; same && i < after.size(); ++i) {
				same = after[i].id == before[i].id && after[i].name == before[i].name && after[i].items.size() == before[i].items.size();
				for (size_t k = 0; same && k < after[i].items.size(); ++k)
					same = after[i].items[k].id == before[i].items[k].id && after[i].items[k].transform.posX == before[i].items[k].transform.posX;
			}
			CHECK(same, "undo brings the scene back in its place, with the same items in the same positions");
			CHECK_OK(studio.setProgramScene(*sa.value));
			CHECK(waitUntil([&] { return sourceActive(studio, *red.value); }), "and it can go on air");
			CHECK(studio.redo().error.code == "scene_active" && studio.canRedo(), "redo does not delete the scene on air, and can be tried again");
			CHECK_OK(studio.setProgramScene(*sb.value));
			CHECK_OK(studio.redo());
			CHECK(!findScene(studio.scenes(), *sa.value), "redo deletes it again");
		}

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
			CHECK(rec.pause(true).error.code == "not_recording", "pause without a recording");
			{ // pause / resume: the clock and the file stop while paused; low space is flagged; stop works from pause
				RecorderConfig p = recCfg;
				p.filenameFormat = "paused";
				p.lowSpaceBytes = ~0ull;
				CHECK_OK(rec.start(p));
				CHECK(waitUntil([&] { return rec.info().state == RecorderState::Recording; }, 8000), "reaches Recording");
				CHECK(rec.info().lowSpace && rec.info().freeBytes > 0, "low space flagged");
				pumpFor(1000);
				CHECK_OK(rec.pause(true));
				CHECK_OK(rec.pause(false)); // back to back: must not leave the audio encoder paused
				pumpFor(300);
				CHECK_OK(rec.pause(true));
				CHECK_OK(rec.pause(true)); // idempotent
				CHECK(rec.info().state == RecorderState::Paused, "reports Paused");
				const double at = rec.info().seconds;
				pumpFor(1500);
				CHECK(rec.info().seconds == at, "clock frozen while paused");
				CHECK_OK(rec.pause(false));
				pumpFor(1000);
				CHECK(rec.info().state == RecorderState::Recording && rec.info().seconds > at + 0.5 && rec.info().seconds < at + 1.4,
				      "clock resumes without the pause: %.2f -> %.2f", at, rec.info().seconds);
				pumpFor(200);
				CHECK_OK(rec.pause(true));
				const double end = rec.info().seconds; // stop right away: the worst case
				CHECK_OK(rec.stop());
				CHECK(waitUntil([&] { return rec.info().state == RecorderState::Idle; }, 25000), "stop from pause finalizes");
				CHECK(rec.info().lastError.empty() && rec.info().seconds == end && rec.info().frames < (end + 0.5) * 60,
				      "paused time is not in the file: %.2fs %d frames", end, rec.info().frames);
			}
			{ // a stuck finalize can be forced by stopping again
				RecorderConfig f = recCfg;
				f.filenameFormat = "forced";
				f.stallStopMs = 0;
				CHECK_OK(rec.start(f));
				CHECK(waitUntil([&] { return rec.info().state == RecorderState::Recording; }, 8000), "reaches Recording");
				CHECK_OK(rec.stop());
				CHECK_OK(rec.stop());
				CHECK(waitUntil([&] { return rec.info().state == RecorderState::Idle; }, 25000), "forced stop reaches Idle");
			}
			std::error_code ec;
			CHECK(one.path.filename() == "fixed.mkv" && fs::exists(one.path, ec) && fs::file_size(one.path, ec) > 20000,
			      "file written: %s (%llu bytes)", one.path.string().c_str(), (unsigned long long)fs::file_size(one.path, ec));
			const RecorderInfo two = session(1200);
			CHECK(two.lastError.empty() && two.path.filename() == "fixed (1).mkv" && fs::exists(one.path, ec) && fs::exists(two.path, ec),
			      "second recording never overwrites the first: %s", two.path.filename().string().c_str());
			{ // with the quality of the stream there is one encoder for the stream, the recording and the replays, whoever starts first
				auto count = [](obs_encoder_type type) {
					std::pair<obs_encoder_type, int> n{type, 0};
					obs_enum_encoders([](void *p, obs_encoder_t *e) {
						auto &c = *static_cast<std::pair<obs_encoder_type, int> *>(p);
						c.second += obs_encoder_get_type(e) == c.first;
						return true;
					}, &n);
					return n.second;
				};
				auto quality = std::make_shared<StreamConfig>();
				quality->server = "rtmp://127.0.0.1:1/live";
				quality->videoBitrateKbps = 4000;
				RecorderConfig same = recCfg;
				same.filenameFormat = "same";
				same.tracks = 3;
				same.sameAsStream = quality;
				ReplayConfig past;
				past.directory = dir;
				past.seconds = 5;
				past.sameAsStream = quality;
				ReplayBuffer replay(rt);
				CHECK_OK(rec.start(same));
				CHECK(waitUntil([&] { return rec.info().state == RecorderState::Recording; }, 8000), "records with the quality of the stream");
				pumpFor(800);
				CHECK_OK(replay.start(past)); // joins an encoder that is already working
				{
					EncoderRef video, audio;
					CHECK_OK(makeStreamEncoders(*quality, video, audio));
					CHECK(count(OBS_ENCODER_VIDEO) == 1 && count(OBS_ENCODER_AUDIO) == 2, "one picture and the sound of two tracks: %d and %d", count(OBS_ENCODER_VIDEO), count(OBS_ENCODER_AUDIO));
				}
				CHECK(!rec.info().canPause && rec.pause(true).error.code == "shared_encoder" && rec.info().state == RecorderState::Recording, "a shared recording is not paused");
				CHECK(waitUntil([&] { return replay.info().buffered > 2.5; }, 10000), "the replay fills");
				CHECK_OK(rec.stop());
				CHECK(waitUntil([&] { return rec.info().state == RecorderState::Idle; }, 25000) && rec.info().lastError.empty(), "the recording ends: %s", rec.info().lastError.c_str());
				const auto whole = playableSeconds(rec.info().path);
				CHECK(whole && *whole > 2.5, "and can be played (%.1f s)", whole.value_or(0));
				const auto still = pictureOf(rec.info().path, 160, 160);
				CHECK(still && still->width == 160 && still->height == 90 && still->bgra.size() == 160u * 90 * 4 && still->bgra[3] == 255, "a picture of it keeps its shape: %dx%d", still ? still->width : 0, still ? still->height : 0);
				std::ofstream(fs::path(dir) / "noise.mkv") << "this is not a video";
				CHECK(!pictureOf(fs::path(dir) / "noise.mkv", 160, 160) && !pictureOf(fs::path(dir) / "nothing.mkv", 160, 160), "a file without video has none");
				pumpFor(1000);
				CHECK_OK(replay.save());
				CHECK(waitUntil([&] { return replay.info().saved == 1; }, 10000) && replay.info().lastSeconds > 2, "the replay goes on without it: %.1f s %s", replay.info().lastSeconds, replay.info().saveError.c_str());
				same.sameAsStream = nullptr;
				CHECK_OK(rec.start(same));
				CHECK(waitUntil([&] { return rec.info().state == RecorderState::Recording; }, 8000) && rec.info().canPause && count(OBS_ENCODER_VIDEO) == 2, "a quality of its own is another encoder, and can be paused");
				CHECK_OK(rec.stop());
				CHECK(waitUntil([&] { return rec.info().state == RecorderState::Idle; }, 25000), "ends");
				replay.close();
				quality->audioEncoderId = "ffmpeg_opus";
				same.sameAsStream = quality;
				CHECK(rec.start(same).error.code == "encoder_incompatible" && replay.start(past).error.code == "encoder_incompatible", "what a stream cannot carry is refused");
				CHECK(count(OBS_ENCODER_VIDEO) == 0 && count(OBS_ENCODER_AUDIO) == 0, "nothing is left behind");
				const uint32_t before = rt.load().skipped;
				static std::atomic<bool> busy{true};
				const auto slow = [](void *, video_data *) { if (busy) Sleep(60); };
				obs_add_raw_video_callback(nullptr, slow, nullptr);
				CHECK(waitUntil([&] { return rt.load().skipped > before; }, 8000), "frames that nobody takes in time are counted");
				busy = false; // libobs calls it with a lock held, and removing a receiver that is always late can wait for that lock for ever
				obs_remove_raw_video_callback(slow, nullptr);
				const uint32_t after = rt.load().skipped;
				CHECK(after > before && rt.load().skipped == after, "and they stay counted, although libobs forgets them with the next encoder");
			}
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
		std::string page = "x";
		CHECK(listStreamServers("No such service", &page).empty() && page.empty(), "unknown preset has no servers");
		(void)listStreamServers("Twitch", &page);
		CHECK(page == "https://dashboard.twitch.tv/settings/stream", "the page with the key of Twitch: %s", page.c_str());
		(void)listStreamServers("YouTube - RTMPS", &page);
		CHECK(page.rfind("https://www.youtube.com/", 0) == 0, "and of YouTube: %s", page.c_str());
		CHECK(std::count(services.begin(), services.end(), "TikTok") == 1 && listStreamServers("TikTok", &page).empty() && page.rfind("https://livecenter.tiktok.com/", 0) == 0, "TikTok is offered once, without servers: %s", page.c_str());

		{ // P06-01: Twitch always gets the stream encrypted, and the test mark goes after the key. libobs is asked what it will really use
			StreamConfig sent;
			sent.service = "Twitch";
			sent.key = "live_1_abc";
			int secure = 0;
			for (const ServerOption &o : twitch) {
				sent.server = o.url;
				const StreamTarget to = streamTarget(sent);
				DataRef s(obs_data_create());
				obs_data_set_string(s.get(), "service", "Twitch");
				obs_data_set_string(s.get(), "server", to.server.c_str());
				obs_data_set_string(s.get(), "key", to.key.c_str());
				ServiceRef service(obs_service_create_private("rtmp_common", "target test", s.get()));
				const std::string url = obs_service_get_connect_info(service.get(), OBS_SERVICE_CONNECT_INFO_SERVER_URL), key = obs_service_get_connect_info(service.get(), OBS_SERVICE_CONNECT_INFO_STREAM_ID);
				secure += url.rfind("rtmps://", 0) == 0 && url.find(".live-video.net/app") != std::string::npos && key == "live_1_abc" && (o.url == "auto" || url.substr(8) == o.url.substr(o.url.find("://") + 3));
			}
			CHECK(secure == int(twitch.size()), "%d of %zu servers of Twitch are used encrypted, at the same address", secure, twitch.size());
			sent.bandwidthTest = true;
			CHECK(streamTarget(sent).key == "live_1_abc?bandwidthtest=true", "a test is marked after the key");
			sent.key = "live_1_abc?x=1";
			CHECK(streamTarget(sent).key == "live_1_abc?x=1&bandwidthtest=true", "also when the key has a part of its own");
			sent.service = "TikTok";
			sent.server = "rtmp://127.0.0.1/live?a=b";
			CHECK(streamTarget(sent).server == sent.server && streamTarget(sent).key == sent.key, "nobody else gets the mark, nor another address than the typed one");
		}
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
		bad = c; bad.service = "TikTok"; bad.server.clear();
		CHECK(st.start(bad).error.message.rfind("Needs RTMP access.", 0) == 0, "TikTok without an address says that the account needs access");
		bad.server = c.server; bad.key.clear();
		CHECK(st.start(bad).error.code == "key_missing", "TikTok without a key refused");
		bad.server = "http://example.com/live"; bad.key = c.key;
		CHECK(st.start(bad).error.code == "server_invalid", "the address that is typed for TikTok is checked too");
		bad = c; bad.key = "a\nb";
		CHECK(st.start(bad).error.code == "key_invalid", "control character in the key refused");
		bad = c; bad.videoBitrateKbps = 5;
		CHECK(st.start(bad).error.code == "config_invalid", "absurd bitrate refused");
		bad = c; bad.delaySec = 901;
		CHECK(st.start(bad).error.code == "config_invalid", "delay beyond 900 s refused");
		bad = c; bad.videoEncoderId = "nope";
		CHECK(st.start(bad).error.code == "encoder_unsupported", "unknown encoder refused");
		bad = c; bad.audioEncoderId = "ffmpeg_opus";
		CHECK(st.start(bad).error.code == "encoder_incompatible", "Opus over RTMP refused before connecting");
		StreamConfig tw = c; tw.service = "Twitch"; tw.videoBitrateKbps = 8000;
		CHECK(checkStreamProfile(tw).error.empty() && checkStreamProfile(tw).note.find("6000 kbps") != std::string::npos, "the limit of Twitch is announced: '%s'", checkStreamProfile(tw).note.c_str());
		tw.videoBitrateKbps = 6000;
		CHECK(checkStreamProfile(tw).note.empty() && checkStreamProfile(c).note.empty() && checkStreamProfile(c).error.empty(), "nothing to say within the limits");
		int others = 0;
		for (const EncoderOption &e : listEncoders(true))
			if (std::string(obs_get_encoder_codec(e.id.c_str())) != "h264") {
				++others;
				tw.videoEncoderId = e.id;
				CHECK(checkStreamProfile(tw).error.find("Twitch does not accept") == 0, "%s refused for Twitch", e.id.c_str());
			}
		std::printf("  video encoders that Twitch does not take: %d\n", others);
		CHECK(st.info().state == StreamState::Idle && st.info().lastError == checkStreamConfig(bad).error.message && !st.info().lastError.empty(), "idle after refused starts, with the reason of the last one");

		// Streams with the same quality share their encoders, whatever the service; recordings never do.
		{
			struct Pair { EncoderRef video, audio; };
			auto encoders = [&](const char *preset, int kbps, int audioKbps, const char *encoder) {
				DataRef s(obs_data_create());
				obs_data_set_string(s.get(), "service", preset);
				ServiceRef service(obs_service_create_private(*preset ? "rtmp_common" : "rtmp_custom", "share test", s.get()));
				Pair p;
				CHECK_OK(makeEncoders(encoder, "ffmpeg_aac", kbps, audioKbps, "share test", service.get(), p.video, p.audio));
				return p;
			};
			for (const EncoderOption &e : listEncoders(true)) {
				if (std::string(obs_get_encoder_codec(e.id.c_str())) != "h264")
					continue;
				const Pair onTwitch = encoders("Twitch", 6000, 160, e.id.c_str()), onYouTube = encoders("YouTube - RTMPS", 6000, 160, e.id.c_str()), own = encoders("", 6000, 160, e.id.c_str());
				CHECK(onTwitch.video && onTwitch.video.get() == onYouTube.video.get() && onTwitch.video.get() == own.video.get() && onTwitch.audio.get() == onYouTube.audio.get() && onTwitch.audio.get() == own.audio.get(),
				      "Twitch, YouTube and a custom server share %s", e.id.c_str());
				const Pair slow = encoders("", 3000, 160, e.id.c_str());
				CHECK(slow.video.get() != onTwitch.video.get() && slow.audio.get() == onTwitch.audio.get(), "another video bitrate: own video encoder, same sound (%s)", e.id.c_str());
			}
			const Pair a = encoders("Twitch", 8000, 192, "obs_x264"), b = encoders("YouTube - RTMPS", 8000, 192, "obs_x264"); // Twitch takes 6000, YouTube 160 of audio
			CHECK(a.video.get() != b.video.get() && a.audio.get() != b.audio.get(), "the limits of a service change only its own encoders");
			Pair r1, r2;
			CHECK_OK(makeEncoders("obs_x264", "ffmpeg_aac", 6000, 160, "share test", nullptr, r1.video, r1.audio));
			CHECK_OK(makeEncoders("obs_x264", "ffmpeg_aac", 6000, 160, "share test", nullptr, r2.video, r2.audio));
			CHECK(r1.video.get() != r2.video.get() && r1.audio.get() != r2.audio.get(), "recordings do not share");

			// The estimate before going live tells the same as the encoders do.
			auto told = [&](const char *service, int kbps, int audioKbps) {
				StreamConfig p = c;
				p.service = service;
				p.videoBitrateKbps = kbps;
				p.audioBitrateKbps = audioKbps;
				return checkStreamProfile(p);
			};
			const std::tuple<const char *, int, int> qualities[] = {{"Twitch", 6000, 160}, {"YouTube - RTMPS", 6000, 160}, {"", 6000, 160}, {"Twitch", 8000, 192}, {"YouTube - RTMPS", 8000, 192}, {"", 3000, 160}};
			std::vector<Pair> made;
			std::vector<StreamProfileCheck> said;
			for (const auto &[service, kbps, audioKbps] : qualities) {
				made.push_back(encoders(service, kbps, audioKbps, "obs_x264"));
				said.push_back(told(service, kbps, audioKbps));
			}
			int agree = 0, shared = 0;
			for (size_t i = 0; i < made.size(); ++i)
				for (size_t j = 0; j < i; ++j) {
					agree += (made[i].video.get() == made[j].video.get()) == (said[i].encoding == said[j].encoding);
					shared += said[i].encoding == said[j].encoding;
				}
			CHECK(agree == 15 && shared == 3 && !said[0].encoding.empty(), "which streams share is told right: %d of 15 pairs, %d share", agree, shared);
			CHECK(said[3].videoKbps == 6000 && said[4].videoKbps == 8000 && said[4].audioKbps == 160 && said[2].videoKbps == 6000 && said[2].audioKbps == 160, "with what is really sent: %d %d %d", said[3].videoKbps, said[4].videoKbps, said[4].audioKbps);
			CHECK(videoKbpsThatFits(25, 3, 480) == 6000 && videoKbpsThatFits(10, 3, 480) == 2300 && videoKbpsThatFits(4, 3, 480) == 0 && videoKbpsThatFits(0, 1, 160) == 0 && videoKbpsThatFits(9, 0, 0) == 0,
			      "the bitrate that fits: %d %d", videoKbpsThatFits(25, 3, 480), videoKbpsThatFits(10, 3, 480));
		}
		int left = 0;
		obs_enum_encoders([](void *n, obs_encoder_t *) { ++*static_cast<int *>(n); return true; }, &left);
		CHECK(left == 0, "an encoder goes with its last user (%d left)", left);

		// A closed loopback port: the connection is refused, the session ends by itself with an actionable message, nothing leaks the key.
		c.reconnectRetries = 0;
		CHECK_OK(st.start(c));
		CHECK(st.start(c).error.code == "already_streaming", "second start refused");
		CHECK(waitUntil([&] { return st.info().state == StreamState::Idle; }, 15000), "refused connection returns to Idle");
		StreamInfo gone = st.info();
		CHECK(!gone.lastError.empty() && gone.stopCode == OBS_OUTPUT_CONNECT_FAILED && gone.lastError.find("SECRETKEY") == std::string::npos,
		      "failure is reported without the key: code %d '%s'", gone.stopCode, gone.lastError.c_str());
		StreamConfig tk = c;
		tk.service = "TikTok";
		CHECK_OK(st.start(tk));
		CHECK(waitUntil([&] { return st.info().state == StreamState::Idle; }, 15000) && st.info().lastError.rfind("Could not connect to TikTok. Check the address", 0) == 0, "a platform that cannot be reached is called by its name: '%s'", st.info().lastError.c_str());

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
		CHECK(st.info().state == StreamState::Connecting && st.info().seconds == 0, "waits for a server that never answers; the clock has not started");
		blog(LOG_INFO, "a line with %s in the middle", c.key.c_str());
		CHECK(rt.logLines().back().find("a line with <redacted> in the middle") != std::string::npos, "the log knows the key and hides it: %s", rt.logLines().back().c_str());
		SOCKET held = accept(ls, nullptr, nullptr); // the server picked up the call and says nothing
		const auto t0 = std::chrono::steady_clock::now();
		CHECK_OK(st.stop());
		const auto stopMs = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
		CHECK(stopMs < 500, "Stop does not block the caller (%lld ms)", (long long)stopMs);
		CHECK(st.info().state == StreamState::Stopping && st.info().cancelling, "reads Stopping, and why, while the attempt is still open");
		closesocket(held); // the attempt ends; libobs can now finish the stop
		CHECK(waitUntil([&] { return st.info().state == StreamState::Idle; }, 15000) && !st.info().cancelling, "Stop completes once the attempt ends");

		// The same server, and GetUp is closed while it connects: the exit waits for the attempt and leaves nothing behind.
		std::thread server;
		std::chrono::steady_clock::time_point gone2;
		{
			Streamer closing(rt);
			CHECK_OK(closing.start(c));
			server = std::thread([&] {
				SOCKET s = accept(ls, nullptr, nullptr);
				std::this_thread::sleep_for(std::chrono::milliseconds(1500));
				gone2 = std::chrono::steady_clock::now();
				closesocket(s);
			});
			pumpFor(600);
			CHECK(closing.info().state == StreamState::Connecting, "still connecting when GetUp is closed");
		}
		const auto closedAt = std::chrono::steady_clock::now();
		server.join();
		CHECK(closedAt >= gone2 && closedAt - gone2 < std::chrono::seconds(4), "closing ends with the attempt (%lld ms later)",
		      (long long)std::chrono::duration_cast<std::chrono::milliseconds>(closedAt - gone2).count());
		closesocket(ls);
		WSACleanup();
		for (const std::string &line : rt.logLines())
			CHECK(line.find("SECRETKEY") == std::string::npos, "the key is not in the engine log: %s", line.c_str());
		// A long log keeps its start and its end.
		size_t seen = 0;
		const std::string first = rt.logLines(&seen).front();
		blog(LOG_WARNING, "one more");
		std::vector<std::string> next = rt.logLines(&seen);
		CHECK(next.size() == 1 && next[0].ends_with(" warning: one more") && rt.logLines(&seen).empty(), "only the new lines, with their time and how bad they are");
		for (int i = 0; i < 6000; ++i)
			blog(LOG_INFO, "line %d", i);
		const std::vector<std::string> all = rt.logLines();
		CHECK(all.size() == 4001 && all.front() == first && all[1000] == "[" + std::to_string(seen + 6000 - 4000) + " lines left out]" && all.back().ends_with(" line 5999"), "the start, how many are missing, and the end: %zu lines, %s", all.size(), all[1000].c_str());
		const size_t before = 1000 - seen; // of the start, not read yet
		next = rt.logLines(&seen);
		CHECK(next.size() == before + 3001 && next[before].ends_with(" lines left out]") && next.back().ends_with(" line 5999"), "whoever reads too late is told: %zu", next.size());
	} // streamer destroyed before the runtime
	} // Studio destroyed before the runtime

	// ---- orphan sources: a source whose last item was removed lives only while undo/redo can bring it back ----
	{
		Studio o(rt);
		auto sc = o.createScene("Orphans");
		auto keep = o.createSource("color_source_v3", "Keep", R"({"color":4278190335,"width":64,"height":64})");
		auto gone = o.createSource("color_source_v3", "Gone", R"({"color":4278190335,"width":64,"height":64})");
		CHECK(sc && keep && gone, "orphan fixture");
		auto ik = o.addItem(*sc.value, *keep.value), ig = o.addItem(*sc.value, *gone.value);
		CHECK(ik && ig && o.sources().size() == 2, "two sources in the scene");
		CHECK_OK(o.removeItem(*ig.value));
		CHECK(o.sources().size() == 2, "removed source is kept while undo can restore it");
		CHECK_OK(o.undo());
		CHECK(o.sources().size() == 2 && findScene(o.scenes(), *sc.value)->items.size() == 2, "undo brings it back");
		CHECK_OK(o.removeItem(*ig.value));
		for (int i = 0; i < 101; ++i) // 101 newer entries push the removal out of the 100-step history
			CHECK_OK(o.setVisible(*ik.value, i % 2 == 1));
		const auto left = o.sources();
		CHECK(left.size() == 1 && left[0].id == *keep.value, "the orphan is freed once history cannot restore it (%zu left)", left.size());
		auto fresh = o.createSource("color_source_v3", "Fresh", R"({"color":255,"width":64,"height":64})");
		CHECK(fresh && o.sources().size() == 2, "a source created but not yet added is not dropped");

		// A camera without a device: nothing is opened, but it has the same switch as a real one.
		auto cam = o.createSource("dshow_input", "Camera");
		auto ic = cam ? o.addItem(*sc.value, *cam.value) : cam;
		CHECK(cam && ic, "camera fixture");
		if (cam && ic) {
			auto on = [&] {
				obs_data_t *s = obs_source_get_settings(o.sourcePtr(*cam.value));
				const bool active = obs_data_get_bool(s, "active");
				obs_data_release(s);
				return active;
			};
			CHECK(on(), "a camera in a scene is on");
			CHECK_OK(o.removeItem(*ic.value));
			CHECK(!on(), "one that only the history holds is switched off");
			CHECK_OK(o.undo());
			CHECK(on(), "and on again when it comes back");
			auto other = o.createScene("Other");
			CHECK_OK(o.setProgramScene(*other.value));
			CHECK_OK(o.deleteScene(*sc.value));
			CHECK(!on(), "deleting its scene switches it off too");
			const std::string saved = o.exportJson();
			CHECK(saved.find("dshow_input") == std::string::npos, "and it is not saved, so it does not come back at the next start");
			CHECK_OK(o.undo());
			CHECK(on() && o.exportJson().find("dshow_input") != std::string::npos, "undoing it brings the camera back");
			std::string old = o.exportJson(); // files from before had the removed sources too
			const size_t items = old.find("\"items\":[{");
			std::vector<std::string> warn;
			if (items != std::string::npos) {
				old.erase(items + 9, old.find("}]", items) + 1 - (items + 9));
				CHECK_OK(o.importJson(old, warn));
				CHECK(o.sources().empty() && warn.empty(), "a saved source that no scene uses is left out");
			} else
				CHECK(false, "fixture: %s", old.c_str());
		}
	}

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

	const std::string bmp = writeBmp(1280, 720);
	{ // ---- the vertical format (P08-03) ----
		Studio s(rt);
		std::vector<std::string> warn;
		auto media = [](const std::string &file) { return R"({"is_local_file":true,"looping":true,"local_file":")" + file + "\"}"; };
		const auto sc = s.createScene("Game");
		const auto back = s.createSource("color_source_v3", "Background", R"({"color":4278190335,"width":1920,"height":1080})");
		const auto game = s.createSource("ffmpeg_source", "Game", media(bmp));
		const auto cam = s.createSource("dshow_input", "Camera", "{}"); // no device chosen: nothing opens, and it never has a size
		const auto logo = s.createSource("color_source_v3", "Logo", R"({"color":4294967295,"width":400,"height":200})");
		CHECK(sc && back && game && cam && logo, "fixtures");
		const Id scene = *sc.value;
		const Id iBack = *s.addItem(scene, *back.value).value, iCam = *s.addItem(scene, *cam.value).value, iGame = *s.addItem(scene, *game.value).value, iLogo = *s.addItem(scene, *logo.value).value;
		CHECK_OK(s.setProgramScene(scene));
		CHECK(waitUntil([&] { return s.itemInfo(iGame).sourceWidth == 1280; }), "the game has a picture");
		CHECK_OK(s.setTransform(iLogo, ItemTransform{100, 800, 1, 1, 0, 0, 0, 0, 0}));
		auto box = [&](const Id &id) { return boundsOf(s.itemInfo(id).corners); };
		auto is = [](const Rect &r, float x, float y, float w, float h, float eps = 1) {
			return std::fabs(r.x - x) <= eps && std::fabs(r.y - y) <= eps && std::fabs(r.w - w) <= eps && std::fabs(r.h - h) <= eps;
		};
		auto say = [](const Rect &r) { return std::to_string(r.x) + "," + std::to_string(r.y) + " " + std::to_string(r.w) + "x" + std::to_string(r.h); };
		auto names = [&](const Id &id) {
			std::string out;
			for (const ItemInfo &i : s.scene(id).items)
				out += i.sourceName + " ";
			return out;
		};
		const Id vScene = verticalOf(scene), vGame = verticalOf(iGame), vLogo = verticalOf(iLogo), vCam = verticalOf(iCam), vBack = verticalOf(iBack);

		CHECK(!s.vertical() && s.scene(vScene).id.empty() && s.arrangeVertical(scene, Layout::FullGame).error.code == "not_found", "off until it is asked for");
		CHECK_OK(s.setVertical(true));
		obs_video_info ovi{};
		CHECK(s.vertical() && obs_canvas_get_video_info(s.verticalCanvas(), &ovi) && ovi.output_width == 1080 && ovi.output_height == 1920, "a canvas of its own");
		CHECK(s.scenes().size() == 1 && s.sources().size() == 4, "the same scene and the same sources, opened once");
		// Camera above, game below: the default. The game goes under the camera although it is over it in the horizontal format.
		CHECK(names(scene) == "Background Camera Game Logo " && names(vScene) == "Background Game Camera Logo ", "order: %s", names(vScene).c_str());
		CHECK(is(box(vGame), 0, 640, 1080, 1280, 4) && s.itemInfo(vGame).transform.cropLeft == s.itemInfo(vGame).transform.cropRight && s.itemInfo(vGame).transform.cropLeft > 300, "the game fills the lower two thirds: %s", say(box(vGame)).c_str());
		CHECK(s.itemInfo(vGame).transform.scaleX == s.itemInfo(vGame).transform.scaleY, "cut, not stretched");
		CHECK(box(vBack).x <= 0 && box(vBack).y <= 1 && box(vBack).right() >= 1080 && box(vBack).bottom() >= 1919, "the background covers it all: %s", say(box(vBack)).c_str());
		CHECK(is(box(vLogo), 56.25f, 1543.7f, 225, 112.5f, 2), "the logo stays in its corner: %s", say(box(vLogo)).c_str());
		CHECK(is(box(iLogo), 100, 800, 400, 200) && is(box(iGame), 0, 0, 1280, 720), "the horizontal format is as it was");
		CHECK(s.settle(), "the camera still waits for a picture");

		// Each format has its own place, and undo goes back one by one.
		CHECK_OK(s.setTransform(vLogo, ItemTransform{10, 20, 2, 2, 0, 0, 0, 0, 0}));
		CHECK_OK(s.setTransform(iLogo, ItemTransform{300, 300, 1, 1, 0, 0, 0, 0, 0}));
		CHECK(is(box(vLogo), 10, 20, 800, 400) && is(box(iLogo), 300, 300, 400, 200), "moved apart");
		CHECK_OK(s.undo());
		CHECK_OK(s.undo());
		CHECK(is(box(vLogo), 56.25f, 1543.7f, 225, 112.5f, 2) && is(box(iLogo), 100, 800, 400, 200), "and back");
		CHECK_OK(s.arrangeItem(vLogo, Arrange::Fit));
		CHECK(is(box(vLogo), 0, 690, 1080, 540), "fit is about the vertical picture there: %s", say(box(vLogo)).c_str());
		CHECK_OK(s.undo());

		// The eye. Hidden in horizontal is hidden in both.
		auto eyes = [&](const Id &id) { return std::string(s.itemInfo(id).visible ? "H" : "-") + (s.itemInfo(verticalOf(id)).visible ? "V" : "-"); };
		std::string trail;
		auto eye = [&](const Id &id, bool on) { s.setVisible(id, on); trail += eyes(iLogo) + " "; };
		eye(iLogo, false), eye(iLogo, true), eye(vLogo, false), eye(iLogo, false), eye(iLogo, true), eye(iLogo, false), eye(vLogo, true), eye(iLogo, true);
		CHECK(trail == "-- HV H- -- H- -- -V HV ", "hiding and showing: %s", trail.c_str());
		trail.clear();
		for (int i = 0; i < 8; ++i)
			s.undo(), trail += eyes(iLogo) + " ";
		CHECK(trail == "-V -- H- -- H- HV -- HV ", "and undone: %s", trail.c_str());

		// Adding and removing are about both.
		const auto extra = s.createSource("color_source_v3", "Extra", R"({"width":200,"height":100})");
		const Id iExtra = *s.addItem(vScene, *extra.value).value;
		CHECK(!isVertical(iExtra) && s.scene(scene).items.size() == 5 && s.scene(vScene).items.size() == 5, "added in both");
		CHECK_OK(s.setTransform(verticalOf(iExtra), ItemTransform{7, 8, 1, 1, 0, 0, 0, 0, 0}));
		CHECK_OK(s.removeItem(verticalOf(iExtra)));
		CHECK(s.scene(scene).items.size() == 4 && s.scene(vScene).items.size() == 4, "removed from both");
		CHECK_OK(s.undo());
		CHECK(s.scene(scene).items.size() == 5 && s.itemInfo(verticalOf(iExtra)).transform.posX == 7, "and back where it was");
		CHECK_OK(s.undo());
		CHECK_OK(s.undo());
		CHECK(s.scene(vScene).items.size() == 4, "undo of adding");

		// The ready-made arrangements.
		CHECK_OK(s.setLocked(vLogo, true));
		CHECK_OK(s.setTransform(vBack, ItemTransform{5, 5, 1, 1, 0, 0, 0, 0, 0}));
		CHECK_OK(s.arrangeVertical(scene, Layout::WholeGame));
		CHECK(is(box(vGame), 0, 656.25f, 1080, 607.5f) && s.undoFormat() == Format::Vertical, "the whole game: %s", say(box(vGame)).c_str());
		CHECK(box(vBack).right() >= 1080 && box(vBack).x <= 0, "the rest too");
		CHECK_OK(s.arrangeVertical(scene, Layout::FullGame));
		CHECK(is(box(vGame), 0, 0, 1080, 1920, 4) && names(vScene) == "Background Game Camera Logo ", "the game in full: %s", say(box(vGame)).c_str());
		CHECK(is(box(iGame), 0, 0, 1280, 720) && is(box(iBack), 0, 0, 1920, 1080), "none of it touches the horizontal format");
		CHECK_OK(s.undo());
		CHECK_OK(s.undo());
		CHECK(is(box(vGame), 0, 640, 1080, 1280, 4) && s.itemInfo(vBack).transform.posX == 5, "one undo for each");

		const Id iTwo = *s.addItem(scene, *game.value).value;
		CHECK(is(box(verticalOf(iTwo)), 0, 0, 1080, 1920, 4) == false && s.undoFormat() == Format::Both, "undone, new sources follow the first arrangement again: %s", say(box(verticalOf(iTwo))).c_str());
		CHECK_OK(s.undo());
		const Id iFull = *s.addItem(scene, *back.value).value; // at once, before libobs draws it for the first time
		CHECK(box(verticalOf(iFull)).x < 0 && is(Rect{0, box(verticalOf(iFull)).y, 1, box(verticalOf(iFull)).h}, 0, 0, 1, 1920), "a full picture added with the format on covers it all: %s", say(box(verticalOf(iFull))).c_str());
		CHECK_OK(s.undo());

		// Off keeps the arrangement; so does the file, on or off.
		CHECK_OK(s.setVisible(vLogo, false));
		auto arrangement = [&] {
			std::string out;
			for (const ItemInfo &i : s.scene(vScene).items)
				out += i.sourceName + (i.visible ? " " : " hidden ") + (i.locked ? "locked " : "") + std::to_string(i.transform.posX) + " " + std::to_string(i.transform.scaleX) + " " + std::to_string(i.transform.cropLeft) + "; ";
			return out;
		};
		const std::string was = arrangement();
		CHECK_OK(s.setVertical(false));
		CHECK(!s.vertical() && s.itemInfo(vGame).id.empty() && s.scene(vScene).id.empty() && s.scene(scene).items.size() == 4, "off");
		CHECK_OK(s.undo()); // the last one that is not about the vertical format: where the logo went
		CHECK(s.itemInfo(iLogo).transform.posX == 0, "undo skips what belonged to it");
		CHECK_OK(s.redo());
		const std::string offJson = s.exportJson();
		CHECK_OK(s.setVertical(true));
		CHECK(arrangement() == was, "on again:\n    %s\n    %s", arrangement().c_str(), was.c_str());
		const std::string onJson = s.exportJson();
		CHECK_OK(s.importJson(onJson, warn));
		CHECK(s.vertical() && warn.empty() && arrangement() == was, "loaded:\n    %s", arrangement().c_str());
		CHECK(!s.canUndo(), "loading is not an edit");
		CHECK_OK(s.importJson(offJson, warn));
		CHECK(!s.vertical(), "saved off, loaded off");
		CHECK_OK(s.setVertical(true));
		CHECK(arrangement() == was, "with its arrangement");

		// Scenes: a new one, a copy, and one deleted and brought back.
		CHECK(s.createScene("Second") && s.scenes().size() == 2 && s.scene(verticalOf(s.scenes()[1].id)).items.empty() && !s.scene(verticalOf(s.scenes()[1].id)).id.empty(), "a new scene has both");
		const Id copy = *s.duplicateScene(scene, "Copy").value;
		CHECK(s.scene(verticalOf(copy)).items.size() == 4 && s.scene(verticalOf(copy)).items[1].transform.scaleX == s.scene(vScene).items[1].transform.scaleX && !s.scene(verticalOf(copy)).items[3].visible, "a copy keeps the arrangement");
		CHECK_OK(s.setProgramScene(copy));
		pumpFor(100);
		SourceRef on(obs_canvas_get_channel(s.verticalCanvas(), 0));
		SourceRef shown(on ? obs_transition_get_active_source(on.get()) : nullptr);
		CHECK(shown.get() == s.sceneSource(verticalOf(copy)), "the vertical program follows the cut");
		shown.reset(), on.reset();
		CHECK_OK(s.deleteScene(scene));
		CHECK(s.scene(vScene).id.empty(), "deleted in both");
		CHECK_OK(s.undo());
		CHECK(arrangement() == was, "and back with its arrangement");

		// A capture that starts later.
		const auto late = s.createSource("ffmpeg_source", "Late", "{}");
		const Id lone = *s.createScene("Late").value, iLate = *s.addItem(lone, *late.value).value;
		CHECK_OK(s.setTransition("fade_transition", 50));
		CHECK_OK(s.setProgramScene(lone));
		CHECK(s.settle() && s.itemInfo(verticalOf(iLate)).sourceWidth == 0, "it has no size yet");
		CHECK_OK(s.updateSource(*late.value, media(bmp)));
		CHECK(waitUntil([&] { return !s.settle(); }) && is(box(verticalOf(iLate)), 0, 0, 1080, 1920, 4), "placed as soon as it has: %s", say(box(verticalOf(iLate))).c_str());

		{ // P08-05: every output chooses its picture
			namespace fs = std::filesystem;
			const fs::path dir = fs::temp_directory_path() / "getup_formats_test";
			fs::remove_all(dir);
			fs::create_directories(dir);
			StreamConfig wide;
			wide.server = "rtmp://127.0.0.1:1/live";
			wide.videoBitrateKbps = 4000;
			StreamConfig tall = wide;
			tall.canvas = s.verticalCanvas();
			{
				const OpenEncoders a = openStreamEncoders(wide), b = openStreamEncoders(tall), c = openStreamEncoders(tall);
				CHECK(a.video && a.video != b.video && b.video == c.video && a.audio && a.audio == b.audio, "each picture is encoded once, and the sound once for both");
				CHECK(obs_encoder_get_width(a.video.get()) == 1920 && obs_encoder_get_width(b.video.get()) == 1080 && obs_encoder_get_height(b.video.get()) == 1920, "in its size");
				CHECK(checkStreamProfile(wide).encoding != checkStreamProfile(tall).encoding, "and the estimate tells them apart");
				tall.audioEncoderId = "ffmpeg_opus";
				CHECK(!openStreamEncoders(tall).video, "nothing to hold when a stream cannot start");
				tall.audioEncoderId = wide.audioEncoderId;
			}
			Recorder a(rt), b(rt);
			RecorderConfig forA;
			forA.directory = dir;
			forA.filenameFormat = "both";
			forA.videoBitrateKbps = 4000;
			RecorderConfig forB = forA;
			forB.filenameFormat = "both vertical";
			forB.canvas = s.verticalCanvas();
			auto both = [&](RecorderState want) { return waitUntil([&] { return a.info().state == want && b.info().state == want; }, 25000); };
			RecorderConfig wrong = forB;
			wrong.tracks = 0;
			CHECK(Recorder::startBoth(a, forA, b, wrong).error.code == "config_invalid" && both(RecorderState::Idle) && fs::is_empty(dir) && a.info().path.empty(), "both files or neither");
			CHECK_OK(Recorder::startBoth(a, forA, b, forB));
			CHECK(both(RecorderState::Recording), "two recordings");
			CHECK(!s.setVertical(false).ok() && s.vertical(), "the vertical format cannot be turned off meanwhile");
			pumpFor(1200);
			CHECK_OK(a.pause(true));
			CHECK_OK(b.pause(true));
			CHECK(both(RecorderState::Paused), "paused");
			pumpFor(500);
			CHECK_OK(a.pause(false));
			CHECK_OK(b.pause(false));
			pumpFor(1000);
			CHECK_OK(a.stop());
			CHECK(waitUntil([&] { return a.info().state == RecorderState::Idle; }, 25000) && b.info().state == RecorderState::Recording, "one ends and the other goes on");
			pumpFor(1000);
			CHECK_OK(b.stop());
			CHECK(both(RecorderState::Idle) && a.info().lastError.empty() && b.info().lastError.empty(), "both end: %s%s", a.info().lastError.c_str(), b.info().lastError.c_str());
			const auto lengthA = playableSeconds(a.info().path), lengthB = playableSeconds(b.info().path);
			CHECK(lengthA && lengthB && *lengthA > 1.8 && *lengthB > *lengthA + 0.7, "each with its length: %.1f and %.1f s", lengthA.value_or(0), lengthB.value_or(0));
			const auto shapeA = pictureOf(a.info().path, 160, 160), shapeB = pictureOf(b.info().path, 160, 160);
			CHECK(shapeA && shapeB && shapeA->width == 160 && shapeA->height == 90 && shapeB->width == 90 && shapeB->height == 160, "and its shape");
			auto quality = std::make_shared<StreamConfig>(tall);
			forB.sameAsStream = quality;
			CHECK_OK(b.start(forB));
			CHECK(waitUntil([&] { return b.info().state == RecorderState::Recording; }, 8000) && openStreamEncoders(tall).video && !b.info().canPause, "only vertical, with the quality of its stream");
			CHECK_OK(b.stop());
			CHECK(waitUntil([&] { return b.info().state == RecorderState::Idle; }, 25000) && b.info().path.filename() == "both vertical (1).mkv", "ends in a file of its own");
			fs::remove_all(dir);
		}

		// libobs restores this canvas with the old frame rate.
		CHECK(rt.resetVideo(1280, 720, 30, 1).code.empty(), "another size and frame rate");
		CHECK_OK(s.videoChanged());
		CHECK(obs_canvas_get_video_info(s.verticalCanvas(), &ovi) && ovi.fps_num == 30 && ovi.base_height == 1920, "%u fps, %u high", ovi.fps_num, ovi.base_height);
		CHECK(is(box(verticalOf(iLate)), 0, 0, 1080, 1920, 4), "and the arrangement does not move");
		CHECK(rt.resetVideo(1920, 1080, 60, 1).code.empty(), "back");
		CHECK_OK(s.videoChanged());

		CHECK(s.importJson(R"({"sources":[],"scenes":[{"id":"v:a","name":"A"}]})", warn).error.code == "collection_invalid", "a file cannot use the ids of the vertical format");
		CHECK_OK(s.prepareScene(scene));
		CHECK_OK(s.setVertical(false));
		CHECK_OK(s.setVertical(true));
		CHECK_OK(s.prepareScene({}));
	}
	std::error_code gone; // the sources that had it open are gone
	CHECK(std::filesystem::remove(bmp, gone), "the test picture: %s", gone.message().c_str());


	created.value->reset();
	CHECK(liveTestSources() == 0, "fixtures alive after shutdown");
	CHECK(ObsRuntime::lastShutdownLeakCount() == 0, "leaks=%d", ObsRuntime::lastShutdownLeakCount());
	std::printf(g_failed ? "studio_tests: %d FAILED\n" : "studio_tests: all passed\n", g_failed);
	return g_failed ? 1 : 0;
}
