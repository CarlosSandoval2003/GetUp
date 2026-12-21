#pragma once
#include "ObsRuntime.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <optional>

struct obs_display;

namespace getup::obs {

// Letterboxed placement of the canvas inside a window, in physical pixels.
struct PreviewFit {
	int x = 0, y = 0, w = 0, h = 0;
	float scale = 1.0f; // window pixels per canvas pixel
};
PreviewFit fitCanvas(uint32_t canvasW, uint32_t canvasH, uint32_t windowW, uint32_t windowH);

struct CanvasPoint {
	float x, y;
};

// Native libobs display on an existing HWND (PLAN 3.3): the program texture is drawn by the
// libobs graphics thread straight into the window's swap chain. No pixel readback, no QImage.
// The caller owns the HWND and must keep it alive until this object is destroyed; all methods
// run on the ObsRuntime owner thread. Must be destroyed before the ObsRuntime.
class Preview {
public:
	// width/height are the window client size in physical pixels (device pixel ratio already applied).
	static Result<std::unique_ptr<Preview>> create(ObsRuntime &runtime, void *hwnd, uint32_t width, uint32_t height);
	~Preview();
	Preview(const Preview &) = delete;
	Preview &operator=(const Preview &) = delete;

	// Call when the window's physical size actually changed (not on every mouse event).
	void resize(uint32_t width, uint32_t height);
	// Hidden/minimized windows are disabled so the graphics thread stops drawing them.
	void setEnabled(bool enabled);

	uint32_t width() const { return width_; }
	uint32_t height() const { return height_; }
	// Frames the draw callback has run (graphics thread); for tests and diagnostics.
	uint64_t drawCount() const { return draws_.load(); }

	// Window pixel -> canvas pixel; nullopt when the point is in the letterbox bars.
	std::optional<CanvasPoint> toCanvas(int px, int py) const;

private:
	Preview() = default;
	static void draw(void *self, uint32_t cx, uint32_t cy);

	obs_display *display_ = nullptr;
	uint32_t width_ = 0, height_ = 0;
	std::atomic<uint64_t> draws_{0};
};

} // namespace getup::obs
