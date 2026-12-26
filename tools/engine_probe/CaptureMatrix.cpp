#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "CaptureMatrix.h"
#include "Recording.h"
#include "SourceCatalog.h"
#include "Studio.h"

#include <obs.h>

#include <cctype>
#include <chrono>
#include <iterator>
#include <string>
#include <cstdint>
#include <fstream>
#include <thread>
#include <vector>

using namespace getup::obs;
namespace fs = std::filesystem;

namespace {

struct Row {
	std::string cls, upstream, result, detail;
	uint32_t w = 0, h = 0;
};

std::string esc(const std::string &s)
{
	std::string o;
	for (char c : s) {
		if (c == '"' || c == '\\')
			o += '\\';
		o += (static_cast<unsigned char>(c) < 0x20) ? ' ' : c;
	}
	return o;
}

} // namespace

void pump(int ms)
{
	const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
	while (std::chrono::steady_clock::now() < end) {
		MSG m;
		while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
			TranslateMessage(&m);
			DispatchMessageW(&m);
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}
}

namespace {

// Picks one real target of a source type's list by its stable value (never the translated label).
// exeFilter (window-like lists): keep only entries whose executable matches, case-insensitively.
bool pickTarget(Studio &studio, const std::string &type, const std::string &property, const std::string &exeFilter, std::string &value,
		size_t &count, std::string &why)
{
	auto lister = studio.createSource(type, "target list");
	if (!lister) {
		why = lister.error.message;
		return false;
	}
	auto choices = listChoices(studio, *lister.value, property);
	studio.deleteSource(*lister.value);
	if (!choices) {
		why = choices.error.message;
		return false;
	}
	auto lower = [](std::string x) {
		for (char &ch : x)
			ch = char(std::tolower(static_cast<unsigned char>(ch)));
		return x;
	};
	count = 0;
	for (const Choice &c : realChoices(*choices.value)) {
		if (!exeFilter.empty()) {
			const size_t i = c.value.rfind(':');
			if (i == std::string::npos || lower(c.value.substr(i + 1)) != lower(exeFilter))
				continue;
		}
		++count;
		if (value.empty())
			value = c.value;
	}
	if (value.empty())
		why = exeFilter.empty() ? "no target listed" : "no visible window of '" + exeFilter + "' in the module's list (is it running and not minimized?)";
	return !value.empty();
}

// Puts one source on air in its own scene and waits for it to report a frame size.
Row probe(Studio &studio, const std::string &cls, const std::string &type, const std::string &settings, int timeoutMs = 6000)
{
	Row r{cls, type, "FAIL", "", 0, 0};
	auto scene = studio.createScene("matrix " + cls);
	auto src = studio.createSource(type, "matrix " + cls, settings);
	if (!scene || !src) {
		r.detail = scene ? src.error.message : scene.error.message;
		return r;
	}
	auto item = studio.addItem(*scene.value, *src.value);
	if (!item || !studio.setProgramScene(*scene.value).ok()) {
		r.detail = "could not put the source on air";
		return r;
	}
	const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
	while (std::chrono::steady_clock::now() < end && captureHealth(studio, *src.value) != CaptureHealth::Producing)
		pump(50);
	for (const auto &s : studio.sources())
		if (s.id == *src.value) {
			r.w = s.width;
			r.h = s.height;
		}
	if (captureHealth(studio, *src.value) == CaptureHealth::Producing) {
		r.result = "PASS";
		r.detail = "frames with a size after on-air";
	} else {
		r.detail = "no frame size within " + std::to_string(timeoutMs) + " ms (health=NoFrames/Inactive)";
	}
	return r;
}

fs::path writeBmp()
{
	const fs::path p = fs::temp_directory_path() / ("getup-matrix-" + std::to_string(GetCurrentProcessId()) + ".bmp");
	constexpr int w = 64, h = 48;
	std::vector<unsigned char> px(w * h * 3);
	for (int y = 0; y < h; ++y)
		for (int x = 0; x < w; ++x) {
			unsigned char *q = &px[(y * w + x) * 3];
			q[0] = static_cast<unsigned char>(x * 4); // B
			q[1] = static_cast<unsigned char>(y * 5); // G
			q[2] = 200;                               // R
		}
	const uint32_t size = 54 + uint32_t(px.size());
	unsigned char hdr[54] = {'B', 'M'};
	auto put32 = [&](int off, uint32_t v) { for (int i = 0; i < 4; ++i) hdr[off + i] = (v >> (8 * i)) & 0xFF; };
	put32(2, size); put32(10, 54); put32(14, 40); put32(18, w); put32(22, h);
	hdr[26] = 1; hdr[28] = 24; put32(34, uint32_t(px.size()));
	std::ofstream f(p, std::ios::binary);
	f.write(reinterpret_cast<char *>(hdr), 54);
	f.write(reinterpret_cast<char *>(px.data()), std::streamsize(px.size()));
	return p;
}

} // namespace

std::string runCaptureMatrix(ObsRuntime &engine, const MatrixOptions &opt, int &failures)
{
	Studio studio(engine);
	std::vector<Row> rows;

	rows.push_back(probe(studio, "color", "color_source_v3", R"({"color":4283782485,"width":640,"height":360})"));
	const fs::path bmp = writeBmp();
	rows.push_back(probe(studio, "image", "image_source", "{\"file\":\"" + esc(bmp.generic_string()) + "\"}"));
	rows.push_back(probe(studio, "text", "text_gdiplus_v3", R"({"text":"GetUp capture matrix"})"));

	if (opt.mediaFile.empty())
		rows.push_back({"media", "ffmpeg_source", "SKIP", "no media file given (--media)", 0, 0});
	else
		rows.push_back(probe(studio, "media", "ffmpeg_source",
				     "{\"is_local_file\":true,\"local_file\":\"" + esc(opt.mediaFile.generic_string()) + "\",\"looping\":true}"));

	// display: first monitor reported by the module (stable id, not the label)
	{
		auto probeSrc = studio.createSource("monitor_capture", "matrix monitor list");
		auto mons = probeSrc ? listChoices(studio, *probeSrc.value, "monitor_id") : Result<std::vector<Choice>>{std::nullopt, probeSrc.error};
		const auto real = mons ? realChoices(*mons.value) : std::vector<Choice>{};
		if (!mons || real.empty()) {
			rows.push_back({"display", "monitor_capture", "SKIP", "no monitor listed: " + (mons ? std::string("empty list") : mons.error.message), 0, 0});
		} else {
			Row r = probe(studio, "display", "monitor_capture", "{\"monitor_id\":\"" + esc(real.front().value) + "\"}");
			r.detail += " (" + std::to_string(real.size()) + " monitor(s) listed)";
			rows.push_back(r);
		}
		if (probeSrc)
			studio.deleteSource(*probeSrc.value);
	}

	// window: a real top-level window of ANOTHER process (libobs hides this process's own windows, which
	// is also how GetUp avoids offering itself); proves enumeration, own-window exclusion and capture
	{
		HWND own = CreateWindowExW(0, L"STATIC", L"GetUp own window", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 20, 20, 300, 200, nullptr, nullptr,
					   GetModuleHandleW(nullptr), nullptr);
		wchar_t exe[MAX_PATH * 2];
		GetModuleFileNameW(nullptr, exe, DWORD(std::size(exe)));
		std::wstring cmd = L"\"" + std::wstring(exe) + L"\" --matrix-window-target";
		STARTUPINFOW si{};
		si.cb = sizeof si;
		PROCESS_INFORMATION pi{};
		const bool started = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
		auto list = studio.createSource("window_capture", "matrix window list");
		const Choice *mine = nullptr;
		std::vector<Choice> wins;
		bool ownListed = false;
		for (int attempt = 0; started && list && !mine && attempt < 40; ++attempt) { // the helper needs a moment to show its window
			pump(250);
			auto l = listChoices(studio, *list.value, "window");
			if (!l)
				break;
			wins = realChoices(*l.value);
			ownListed = false;
			for (const Choice &c : wins) {
				if (c.label.find("GetUp capture target") != std::string::npos)
					mine = &c;
				if (c.label.find("GetUp own window") != std::string::npos)
					ownListed = true;
			}
		}
		if (!started || !list) {
			rows.push_back({"window", "window_capture", "FAIL", "could not start the helper window process", 0, 0});
		} else if (!mine) {
			rows.push_back({"window", "window_capture", "FAIL", "helper window never appeared in the module's list (" + std::to_string(wins.size()) + " windows listed)", 0, 0});
		} else {
			Row r = probe(studio, "window", "window_capture", "{\"window\":\"" + esc(mine->value) + "\"}");
			r.detail += "; " + std::to_string(wins.size()) + " windows listed, own window " + (ownListed ? "LISTED" : "not listed (excluded upstream)");
			if (ownListed)
				r.result = "FAIL";
			rows.push_back(r);
		}
		if (list)
			studio.deleteSource(*list.value);
		if (started) { // only the process created above
			TerminateProcess(pi.hProcess, 0);
			CloseHandle(pi.hThread);
			CloseHandle(pi.hProcess);
		}
		DestroyWindow(own);
	}

	if (opt.gameExe.empty()) {
		rows.push_back({"game", "game_capture", "SKIP", "needs a running game: pass --game-exe <exe> (manual test, PLAN P02-06)", 0, 0});
	} else {
		std::string value, why;
		size_t n = 0;
		if (!pickTarget(studio, "game_capture", "window", opt.gameExe, value, n, why))
			rows.push_back({"game", "game_capture", "FAIL", why, 0, 0});
		else
			rows.push_back(probe(studio, "game", "game_capture", "{\"window\":\"" + esc(value) + "\",\"capture_mode\":\"window\",\"priority\":1}", 30000));
	}

	// camera / capture card: opens real hardware, so only with explicit authorization
	{
		auto list = studio.createSource("dshow_input", "matrix camera list");
		auto devs = list ? listChoices(studio, *list.value, "video_device_id") : Result<std::vector<Choice>>{std::nullopt, list.error};
		std::string names;
		if (devs)
			for (const Choice &c : realChoices(*devs.value))
				names += (names.empty() ? "" : ", ") + c.label;
		if (!devs)
			rows.push_back({"video_device", "dshow_input", "FAIL", "device list: " + devs.error.message, 0, 0});
		else if (names.empty())
			rows.push_back({"video_device", "dshow_input", "SKIP", "no DirectShow video device present", 0, 0});
		else if (!opt.includeCamera)
			rows.push_back({"video_device", "dshow_input", "SKIP", "device(s) listed [" + names + "] but not opened: needs the owner's authorization (--include-camera)", 0, 0});
		else {
			const auto real = realChoices(*devs.value);
			rows.push_back(probe(studio, "video_device", "dshow_input", "{\"video_device_id\":\"" + esc(real.front().value) + "\"}", 10000));
		}
		if (list)
			studio.deleteSource(*list.value);
	}

	std::error_code ec;
	fs::remove(bmp, ec);

	std::string j = std::string("{\n  \"engineVersion\": \"") + obs_get_version_string() + "\",\n  \"classes\": [\n";
	for (size_t i = 0; i < rows.size(); ++i) {
		const Row &r = rows[i];
		failures += (r.result == "FAIL");
		j += "    {\"class\": \"" + r.cls + "\", \"upstreamId\": \"" + r.upstream + "\", \"result\": \"" + r.result + "\", \"width\": " + std::to_string(r.w) +
		     ", \"height\": " + std::to_string(r.h) + ", \"detail\": \"" + esc(r.detail) + "\"}" + (i + 1 < rows.size() ? ",\n" : "\n");
	}
	return j + "  ]\n}\n";
}

int runWindowTarget()
{
	WNDCLASSW wc{};
	wc.lpfnWndProc = DefWindowProcW;
	wc.hInstance = GetModuleHandleW(nullptr);
	wc.lpszClassName = L"GetUpCaptureTarget";
	wc.hbrBackground = CreateSolidBrush(RGB(200, 60, 60));
	RegisterClassW(&wc);
	CreateWindowExW(0, L"GetUpCaptureTarget", L"GetUp capture target", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 60, 60, 480, 300, nullptr, nullptr,
			GetModuleHandleW(nullptr), nullptr);
	pump(40000); // the parent terminates this process when done; the timeout only bounds an orphan
	return 0;
}

int recordCapture(ObsRuntime &engine, const std::string &cls, const std::string &exe, const fs::path &out, int seconds, std::string &report)
{
	auto fail = [&](const std::string &why) {
		report = "{\"class\": \"" + cls + "\", \"result\": \"FAIL\", \"detail\": \"" + esc(why) + "\"}";
		return 2;
	};
	Studio studio(engine);
	std::string type, property;
	if (cls == "display") type = "monitor_capture", property = "monitor_id";
	else if (cls == "window") type = "window_capture", property = "window";
	else if (cls == "video_device") type = "dshow_input", property = "video_device_id";
	else if (cls == "game") type = "game_capture", property = "window"; // hooks the game's graphics API, so it needs time to attach
	else if (cls == "address") type = "ffmpeg_source", property = "input"; // here 'exe' is the address
	else return fail("unknown class");

	std::string value = cls == "address" ? exe : "", why;
	size_t count = 0;
	if (value.empty() && !pickTarget(studio, type, property, cls == "display" || cls == "video_device" ? "" : exe, value, count, why))
		return fail(why);
	const std::string extra = cls == "game" ? ",\"capture_mode\":\"window\",\"priority\":1" : cls == "address" ? ",\"is_local_file\":false" : "";

	auto scene = studio.createScene("record capture");
	auto src = studio.createSource(type, "record " + cls, "{\"" + property + "\":\"" + esc(value) + "\"" + extra + "}");
	if (!scene || !src || !studio.addItem(*scene.value, *src.value) || !studio.setProgramScene(*scene.value).ok())
		return fail("could not put the source on air");
	const int waitSec = cls == "game" ? 30 : 10;
	const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(waitSec);
	while (std::chrono::steady_clock::now() < end && captureHealth(studio, *src.value) != CaptureHealth::Producing)
		pump(50);
	uint32_t w = 0, h = 0;
	for (const auto &s : studio.sources())
		if (s.id == *src.value) w = s.width, h = s.height;
	if (!w)
		return fail("source produced no frames within " + std::to_string(waitSec) + " s");

	RecordingRequest req;
	req.outputPath = out;
	req.durationSeconds = seconds;
	req.useFixtureScene = false;
	const RecordingResult r = recordFixture(engine, req);
	if (!r.ok)
		return fail(r.error.message);
	report = "{\"class\": \"" + cls + "\", \"result\": \"RECORDED\", \"targetsMatching\": " + std::to_string(count) + ", \"sourceWidth\": " +
		 std::to_string(w) + ", \"sourceHeight\": " + std::to_string(h) + ", \"frames\": " + std::to_string(r.totalFrames) + "}";
	return 0;
}
