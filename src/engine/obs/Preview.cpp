#include "Preview.h"

#include <obs.h>

#include <algorithm>
#include <cmath>

namespace getup::obs {

PreviewFit fitCanvas(uint32_t canvasW, uint32_t canvasH, uint32_t windowW, uint32_t windowH)
{
	PreviewFit f;
	if (canvasW == 0 || canvasH == 0 || windowW == 0 || windowH == 0)
		return f;
	// Same letterboxing rule as the OBS frontend (display-helpers.hpp GetScaleAndCenterPos).
	const double winAspect = double(windowW) / double(windowH);
	const double baseAspect = double(canvasW) / double(canvasH);
	int newW, newH;
	if (winAspect > baseAspect) {
		f.scale = float(windowH) / float(canvasH);
		newW = int(double(windowH) * baseAspect);
		newH = int(windowH);
	} else {
		f.scale = float(windowW) / float(canvasW);
		newW = int(windowW);
		newH = int(float(windowW) / baseAspect);
	}
	f.w = newW;
	f.h = newH;
	f.x = int(windowW) / 2 - newW / 2;
	f.y = int(windowH) / 2 - newH / 2;
	return f;
}

namespace {
// gs_effect_set_color takes 0xAARRGGBB (checked on screen: the reverse order drew the accent orange).
constexpr uint32_t kAccent = 0xFF6EA8FF; // DESIGN accent #6EA8FF
constexpr uint32_t kHandleFill = 0xFFFFFFFF;
constexpr uint32_t kHandleEdge = 0xFF101827; // accentOn
constexpr uint32_t kGuide = 0xFFFFB84D;     // warning #FFB84D
constexpr uint32_t kZone = 0x80000000;

bool videoInfo(obs_canvas_t *canvas, obs_video_info &ovi) { return canvas ? obs_canvas_get_video_info(canvas, &ovi) : obs_get_video_info(&ovi); }

struct Solid {
	gs_effect_t *effect = obs_get_base_effect(OBS_EFFECT_SOLID);
	gs_eparam_t *color = effect ? gs_effect_get_param_by_name(effect, "color") : nullptr;
	// Filled rectangle w x h at (x, y), rotated by `radians` around (x, y); window pixels.
	void rect(uint32_t abgr, float x, float y, float w, float h, float radians = 0) const
	{
		gs_effect_set_color(color, abgr);
		gs_matrix_push();
		gs_matrix_translate3f(x, y, 0);
		if (radians != 0)
			gs_matrix_rotaa4f(0, 0, 1, radians);
		while (gs_effect_loop(effect, "Solid"))
			gs_draw_sprite(nullptr, 0, uint32_t(std::lround(w)), uint32_t(std::lround(h)));
		gs_matrix_pop();
	}
	void line(uint32_t abgr, getup::Point a, getup::Point b, float thickness) const
	{
		const float dx = b.x - a.x, dy = b.y - a.y, len = std::sqrt(dx * dx + dy * dy);
		if (len < 0.5f)
			return;
		gs_matrix_push();
		gs_matrix_translate3f(a.x, a.y, 0);
		gs_matrix_rotaa4f(0, 0, 1, std::atan2(dy, dx));
		gs_matrix_translate3f(0, -thickness / 2, 0);
		gs_effect_set_color(color, abgr);
		while (gs_effect_loop(effect, "Solid"))
			gs_draw_sprite(nullptr, 0, uint32_t(std::lround(len)), uint32_t(std::lround(thickness)));
		gs_matrix_pop();
	}
};

void drawOverlay(const PreviewOverlay &o, const PreviewFit &fit, uint32_t cx, uint32_t cy, float ui)
{
	if ((!o.active && o.zones.empty()) || fit.w <= 0)
		return;
	const Solid solid;
	if (!solid.effect || !solid.color)
		return;
	auto win = [&](getup::Point p) { return getup::Point{fit.x + p.x * fit.scale, fit.y + p.y * fit.scale}; };
	gs_viewport_push();
	gs_projection_push();
	gs_ortho(0.0f, float(cx), 0.0f, float(cy), -100.0f, 100.0f); // window pixels, y down
	gs_set_viewport(0, 0, int(cx), int(cy));
	gs_blend_state_push();
	gs_enable_blending(true);
	gs_blend_function(GS_BLEND_SRCALPHA, GS_BLEND_INVSRCALPHA);

	for (const getup::Rect &z : o.zones) {
		const getup::Point a = win({z.x, z.y}), b = win({z.right(), z.bottom()});
		solid.rect(kZone, a.x, a.y, b.x - a.x, b.y - a.y);
		const float edge = std::max(1.0f, std::round(ui)); // on the side of the free part
		solid.rect(kGuide, a.x, z.y <= 0 ? b.y - edge : a.y, b.x - a.x, edge);
	}
	if (o.active) {
		for (const getup::Guide &g : o.guides) {
			if (g.vertical)
				solid.rect(kGuide, std::floor(fit.x + g.at * fit.scale), float(fit.y), std::max(1.0f, std::round(ui)), float(fit.h));
			else
				solid.rect(kGuide, float(fit.x), std::floor(fit.y + g.at * fit.scale), float(fit.w), std::max(1.0f, std::round(ui)));
		}
		const getup::Point ring[4] = {win(o.corners[0]), win(o.corners[1]), win(o.corners[3]), win(o.corners[2])};
		const float edge = std::max(2.0f, std::round(2.0f * ui));
		for (int i = 0; i < 4; ++i)
			solid.line(kAccent, ring[i], ring[(i + 1) % 4], edge);
		if (o.handles) {
			const getup::Rect box = getup::boundsOf(o.corners);
			const float size = std::round(9.0f * ui), border = std::max(1.0f, std::round(ui));
			for (getup::Handle h : {getup::Handle::TopLeft, getup::Handle::Top, getup::Handle::TopRight, getup::Handle::Right,
						getup::Handle::BottomRight, getup::Handle::Bottom, getup::Handle::BottomLeft, getup::Handle::Left}) {
				const getup::Point c = win(getup::handlePoint(box, h));
				const float x = std::round(c.x - size / 2), y = std::round(c.y - size / 2);
				solid.rect(kHandleEdge, x - border, y - border, size + 2 * border, size + 2 * border);
				solid.rect(kHandleFill, x, y, size, size);
			}
		}
	}
	gs_blend_state_pop();
	gs_projection_pop();
	gs_viewport_pop();
}
} // namespace

// Runs on the libobs graphics thread inside the display's graphics context. Reads only the
// canvas size and the atomic counter; nothing here touches Qt or blocks.
void Preview::draw(void *param, uint32_t cx, uint32_t cy)
{
	auto *self = static_cast<Preview *>(param);
	std::lock_guard<std::mutex> canvas(self->canvasLock_);
	obs_video_info ovi{};
	if (!videoInfo(self->canvas_, ovi))
		return;
	const PreviewFit fit = fitCanvas(ovi.base_width, ovi.base_height, cx, cy);
	if (fit.w <= 0 || fit.h <= 0)
		return;

	obs_source_t *scene = nullptr;
	{
		std::lock_guard<std::mutex> lock(self->sceneLock_);
		if (self->scene_)
			scene = obs_weak_source_get_source(self->scene_); // null if the Studio already destroyed it
	}
	gs_viewport_push();
	gs_projection_push();
	gs_ortho(0.0f, float(ovi.base_width), 0.0f, float(ovi.base_height), -100.0f, 100.0f);
	gs_set_viewport(fit.x, fit.y, fit.w, fit.h);
	if (scene) { // a scene is not composited anywhere: black canvas first, then the scene itself
		const Solid solid;
		if (solid.effect && solid.color)
			solid.rect(0xFF000000, 0, 0, float(ovi.base_width), float(ovi.base_height));
		obs_source_video_render(scene);
		obs_source_release(scene);
	} else if (self->canvas_) {
		obs_render_canvas_texture_src_color_only(self->canvas_);
	} else {
		obs_render_main_texture_src_color_only();
	}
	gs_load_vertexbuffer(nullptr);
	gs_projection_pop();
	gs_viewport_pop();
	PreviewOverlay overlay;
	{
		std::lock_guard<std::mutex> lock(self->overlayLock_);
		overlay = self->overlay_;
	}
	drawOverlay(overlay, fit, cx, cy, self->uiScale_.load());
	++self->draws_;
}

Result<std::unique_ptr<Preview>> Preview::create(ObsRuntime &rt, void *hwnd, uint32_t width, uint32_t height)
{
	using R = Result<std::unique_ptr<Preview>>;
	if (!rt.onOwnerThread())
		return R{std::nullopt, {"wrong_thread", "Engine calls must run on the thread that created the runtime.", {}}};
	if (!hwnd || width == 0 || height == 0)
		return R{std::nullopt, {"config_invalid", "A preview needs a valid window handle and a non-empty size.", {}}};

	std::unique_ptr<Preview> p(new Preview);
	gs_init_data info{};
	info.window.hwnd = hwnd;
	info.cx = width;
	info.cy = height;
	info.format = GS_BGRA;
	info.zsformat = GS_ZS_NONE;
	info.adapter = 0; // libobs ignores the field for swap chains and uses the video adapter's device
	p->display_ = obs_display_create(&info, 0xFF202020);
	if (!p->display_)
		return R{std::nullopt, {"preview_failed", "libobs could not create a display on the window (swap chain creation failed).", {}}};
	p->width_ = width;
	p->height_ = height;
	obs_display_add_draw_callback(p->display_, &Preview::draw, p.get());
	return R{std::move(p), {}};
}

Preview::~Preview()
{
	setScene(nullptr);
	if (!display_)
		return;
	// Callback first (waits for an in-flight draw), then the swap chain; the HWND must still exist.
	obs_display_remove_draw_callback(display_, &Preview::draw, this);
	obs_display_destroy(display_);
}

void Preview::resize(uint32_t width, uint32_t height)
{
	if (width == 0 || height == 0 || (width == width_ && height == height_))
		return;
	width_ = width;
	height_ = height;
	obs_display_resize(display_, width, height);
}

void Preview::setEnabled(bool enabled) { obs_display_set_enabled(display_, enabled); }

void Preview::setBars(uint32_t rgb) { obs_display_set_background_color(display_, 0xFF000000 | (rgb & 0xFF) << 16 | (rgb & 0xFF00) | rgb >> 16); } // libobs wants red in the lowest byte

std::optional<CanvasPoint> Preview::toCanvas(int px, int py) const
{
	const PreviewFit f = fit();
	if (f.w <= 0 || px < f.x || py < f.y || px >= f.x + f.w || py >= f.y + f.h)
		return std::nullopt;
	return CanvasPoint{float(px - f.x) / f.scale, float(py - f.y) / f.scale};
}

} // namespace getup::obs

namespace getup::obs {

PreviewFit Preview::fit() const
{
	obs_video_info ovi{};
	if (!videoInfo(canvas_, ovi))
		return {};
	return fitCanvas(ovi.base_width, ovi.base_height, width_, height_);
}

CanvasPoint Preview::toCanvasUnclipped(float px, float py) const
{
	const PreviewFit f = fit();
	if (f.scale <= 0)
		return {0, 0};
	return {(px - f.x) / f.scale, (py - f.y) / f.scale};
}

void Preview::setOverlay(const PreviewOverlay &overlay)
{
	std::lock_guard<std::mutex> lock(overlayLock_);
	overlay_ = overlay;
}

void Preview::setScene(obs_source_t *scene, obs_canvas_t *canvas)
{
	obs_canvas_t *left = nullptr;
	if (canvas != canvas_) {
		obs_canvas_t *next = obs_canvas_get_ref(canvas);
		std::lock_guard<std::mutex> lock(canvasLock_);
		left = canvas_;
		canvas_ = next;
	}
	obs_weak_source_t *weak = scene ? obs_source_get_weak_source(scene) : nullptr;
	obs_weak_source_t *old;
	{
		std::lock_guard<std::mutex> lock(sceneLock_);
		old = scene_;
		scene_ = weak;
	}
	if (showing_) // the draw callback may still hold a strong ref for this frame; that is fine, the count is ours
		obs_source_dec_showing(showing_);
	if (showing_)
		obs_source_release(showing_);
	showing_ = scene ? obs_source_get_ref(scene) : nullptr;
	if (showing_)
		obs_source_inc_showing(showing_);
	if (old)
		obs_weak_source_release(old);
	obs_canvas_release(left); // after its scene
}

void Preview::setUiScale(float scale) { uiScale_ = std::max(1.0f, scale); }

} // namespace getup::obs
