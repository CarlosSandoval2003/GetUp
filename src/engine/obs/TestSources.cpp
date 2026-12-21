#include "TestSources.h"

#include <obs.h>
#include <util/platform.h>

#include <atomic>
#include <cmath>
#include <thread>
#include <vector>

namespace getup::obs {

namespace {

std::atomic<int> g_live{0};

// ---- pattern -------------------------------------------------------------
// Geometry is expressed in fractions of the canvas so any resolution works:
//   top half:    8 vertical bars (white yellow cyan green magenta red blue black)
//   bottom half: mid-gray background with a white square sliding right at
//                kMarkerSpeed canvas-widths-of-480px per second, wrapping.
// Bars use only 0/255 channels so sRGB/linear handling cannot change them.
constexpr uint32_t kBars[8] = {0xFFFFFFFF, 0xFFFFFF00, 0xFF00FFFF, 0xFF00FF00,
			       0xFFFF00FF, 0xFFFF0000, 0xFF0000FF, 0xFF000000}; // 0xAARRGGBB (gs_effect_set_color)
constexpr uint32_t kBottomBg = 0xFF404040;
constexpr uint32_t kWhite = 0xFFFFFFFF;
constexpr float kMarkerPxPerSec = 480.0f; // at 1920 wide; scaled with width
constexpr float kMarkerSizeFrac = 0.0625f; // of canvas width

struct Pattern {
	uint32_t width = 1920;
	uint32_t height = 1080;
	float t = 0.0f;
};

const char *patternName(void *) { return "GetUp test pattern"; }

void *patternCreate(obs_data_t *settings, obs_source_t *)
{
	auto *p = new Pattern;
	++g_live;
	p->width = static_cast<uint32_t>(obs_data_get_int(settings, "width"));
	p->height = static_cast<uint32_t>(obs_data_get_int(settings, "height"));
	return p;
}
void patternDestroy(void *d)
{
	delete static_cast<Pattern *>(d);
	--g_live;
}
uint32_t patternW(void *d) { return static_cast<Pattern *>(d)->width; }
uint32_t patternH(void *d) { return static_cast<Pattern *>(d)->height; }
void patternDefaults(obs_data_t *s)
{
	obs_data_set_default_int(s, "width", 1920);
	obs_data_set_default_int(s, "height", 1080);
}
void patternTick(void *d, float seconds) { static_cast<Pattern *>(d)->t += seconds; }

// Same begin/pass/end sequence as OBS' color_source: gs_effect_loop would nest inside the
// effect libobs already has active while rendering a scene.
void rect(gs_effect_t *solid, gs_eparam_t *color, uint32_t abgr, float x, float y, float w, float h)
{
	gs_technique_t *tech = gs_effect_get_technique(solid, "Solid");
	gs_effect_set_color(color, abgr);
	gs_matrix_push();
	gs_matrix_translate3f(x, y, 0.0f);
	gs_technique_begin(tech);
	gs_technique_begin_pass(tech, 0);
	gs_draw_sprite(nullptr, 0, static_cast<uint32_t>(w), static_cast<uint32_t>(h));
	gs_technique_end_pass(tech);
	gs_technique_end(tech);
	gs_matrix_pop();
}

void patternRender(void *d, gs_effect_t *)
{
	auto *p = static_cast<Pattern *>(d);
	gs_effect_t *solid = obs_get_base_effect(OBS_EFFECT_SOLID);
	gs_eparam_t *color = gs_effect_get_param_by_name(solid, "color");
	const float w = static_cast<float>(p->width), h = static_cast<float>(p->height);

	const float barW = w / 8.0f;
	for (int i = 0; i < 8; ++i)
		rect(solid, color, kBars[i], barW * i, 0.0f, barW, h / 2.0f);
	rect(solid, color, kBottomBg, 0.0f, h / 2.0f, w, h / 2.0f);

	const float size = w * kMarkerSizeFrac;
	const float travel = w - size;
	const float x = std::fmod(p->t * kMarkerPxPerSec * (w / 1920.0f), travel);
	rect(solid, color, kWhite, x, h * 0.65f, size, size);
}

// ---- tone ----------------------------------------------------------------
struct Tone {
	obs_source_t *source = nullptr;
	std::atomic<bool> stop{false};
	std::thread worker;
};

const char *toneName(void *) { return "GetUp test tone"; }

void toneRun(Tone *t)
{
	constexpr uint32_t rate = 48000;
	constexpr uint32_t chunk = 480; // 10 ms
	constexpr double freq = 440.0;
	constexpr double kPi = 3.14159265358979323846;
	std::vector<float> samples(chunk);
	const uint64_t t0 = os_gettime_ns();
	uint64_t n = 0;
	while (!t->stop.load()) {
		for (uint32_t i = 0; i < chunk; ++i)
			samples[i] = 0.5f * static_cast<float>(std::sin(2.0 * kPi * freq * static_cast<double>(n * chunk + i) / rate));
		obs_source_audio a{};
		a.data[0] = reinterpret_cast<const uint8_t *>(samples.data());
		a.data[1] = a.data[0]; // identical L/R (planar)
		a.frames = chunk;
		a.speakers = SPEAKERS_STEREO;
		a.format = AUDIO_FORMAT_FLOAT_PLANAR;
		a.samples_per_sec = rate;
		a.timestamp = t0 + n * chunk * 1000000000ULL / rate;
		obs_source_output_audio(t->source, &a);
		++n;
		// Stay ~20 ms ahead of real time, never behind the sample clock.
		const uint64_t next = t0 + n * chunk * 1000000000ULL / rate;
		if (next > 20000000ULL && next - 20000000ULL > os_gettime_ns())
			os_sleepto_ns(next - 20000000ULL);
	}
}

void *toneCreate(obs_data_t *, obs_source_t *source)
{
	auto *t = new Tone;
	++g_live;
	t->source = source;
	t->worker = std::thread(toneRun, t);
	return t;
}
void toneDestroy(void *d)
{
	auto *t = static_cast<Tone *>(d);
	t->stop = true;
	if (t->worker.joinable())
		t->worker.join();
	delete t;
	--g_live;
}

} // namespace

int liveTestSources() { return g_live.load(); }

void registerTestSources()
{
	obs_source_info pat{};
	pat.id = kTestPatternId;
	pat.type = OBS_SOURCE_TYPE_INPUT;
	pat.output_flags = OBS_SOURCE_VIDEO;
	pat.get_name = patternName;
	pat.create = patternCreate;
	pat.destroy = patternDestroy;
	pat.get_width = patternW;
	pat.get_height = patternH;
	pat.get_defaults = patternDefaults;
	pat.video_tick = patternTick;
	pat.video_render = patternRender;
	obs_register_source(&pat);

	obs_source_info tone{};
	tone.id = kTestToneId;
	tone.type = OBS_SOURCE_TYPE_INPUT;
	tone.output_flags = OBS_SOURCE_AUDIO;
	tone.get_name = toneName;
	tone.create = toneCreate;
	tone.destroy = toneDestroy;
	obs_register_source(&tone);
}

} // namespace getup::obs
