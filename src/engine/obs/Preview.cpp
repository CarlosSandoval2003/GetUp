#include "Preview.h"

#include <obs.h>

#include <algorithm>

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

// Runs on the libobs graphics thread inside the display's graphics context. Reads only the
// canvas size and the atomic counter; nothing here touches Qt or blocks.
void Preview::draw(void *param, uint32_t cx, uint32_t cy)
{
	auto *self = static_cast<Preview *>(param);
	obs_video_info ovi{};
	if (!obs_get_video_info(&ovi))
		return;
	const PreviewFit fit = fitCanvas(ovi.base_width, ovi.base_height, cx, cy);
	if (fit.w <= 0 || fit.h <= 0)
		return;

	gs_viewport_push();
	gs_projection_push();
	gs_ortho(0.0f, float(ovi.base_width), 0.0f, float(ovi.base_height), -100.0f, 100.0f);
	gs_set_viewport(fit.x, fit.y, fit.w, fit.h);
	obs_render_main_texture_src_color_only();
	gs_load_vertexbuffer(nullptr);
	gs_projection_pop();
	gs_viewport_pop();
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

std::optional<CanvasPoint> Preview::toCanvas(int px, int py) const
{
	obs_video_info ovi{};
	if (!obs_get_video_info(&ovi))
		return std::nullopt;
	const PreviewFit f = fitCanvas(ovi.base_width, ovi.base_height, width_, height_);
	if (f.w <= 0 || px < f.x || py < f.y || px >= f.x + f.w || py >= f.y + f.h)
		return std::nullopt;
	return CanvasPoint{float(px - f.x) / f.scale, float(py - f.y) / f.scale};
}

} // namespace getup::obs
