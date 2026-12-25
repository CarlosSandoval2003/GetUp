#pragma once
#include "Geometry.h"
#include "ObsRuntime.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <vector>

struct obs_display;
struct obs_source;
struct obs_weak_source;
struct obs_canvas;
typedef struct obs_canvas obs_canvas_t;
typedef struct obs_source obs_source_t;
typedef struct obs_weak_source obs_weak_source_t;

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

// What the display draws on top of the canvas for the selected item (window-space, drawn by the graphics thread):
// the outline of the item, eight size handles (unrotated, unlocked items only) and the alignment guides while dragging.
struct PreviewOverlay {
	bool active = false;
	getup::Point corners[4]; // canvas pixels, the item's box corners in the order of ItemInfo::corners
	bool handles = false;
	std::vector<getup::Guide> guides; // canvas pixels
	std::vector<getup::Rect> zones;   // canvas pixels: shaded, for what the app of the viewer covers. Drawn also when nothing is selected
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
	// The colour beside the picture, 0xRRGGBB.
	void setBars(uint32_t rgb);

	uint32_t width() const { return width_; }
	uint32_t height() const { return height_; }
	// Frames the draw callback has run (graphics thread); for tests and diagnostics.
	uint64_t drawCount() const { return draws_.load(); }

	// Window pixel -> canvas pixel; nullopt when the point is in the letterbox bars.
	std::optional<CanvasPoint> toCanvas(int px, int py) const;
	// What the display shows: nullptr = the program (main texture); a scene source = that scene rendered on its own
	// (Studio Mode's preview). Keeps a weak reference and marks the scene "showing" so its captures run; pass nullptr or
	// destroy the Preview to release. `canvas`: the vertical one, of which it is the program or a scene; nullptr = the main one. It keeps a
	// reference to it, and after this call the graphics thread no longer looks at the previous one. Owner thread.
	void setScene(obs_source_t *scene, obs_canvas_t *canvas = nullptr);
	// Same without the bars test: items may stick out of the canvas and still be grabbed.
	CanvasPoint toCanvasUnclipped(float px, float py) const;
	PreviewFit fit() const; // where the canvas sits in the window now
	// Selection outline, handles and guides. Thread-safe against the graphics thread; cheap to call on every mouse move.
	void setOverlay(const PreviewOverlay &overlay);
	// Device pixel ratio of the window, so handles keep a usable size on scaled screens.
	void setUiScale(float scale);
	float uiScale() const { return uiScale_.load(); }

private:
	Preview() = default;
	static void draw(void *self, uint32_t cx, uint32_t cy);

	obs_display *display_ = nullptr;
	uint32_t width_ = 0, height_ = 0;
	std::atomic<uint64_t> draws_{0};
	std::atomic<float> uiScale_{1.0f};
	std::mutex canvasLock_; // held by the graphics thread while it draws
	obs_canvas_t *canvas_ = nullptr;
	std::mutex sceneLock_;
	obs_weak_source_t *scene_ = nullptr; // weak: the Studio owns the scene; showing count held while set
	obs_source_t *showing_ = nullptr;    // strong ref only for the inc/dec_showing pair, owner thread
	mutable std::mutex overlayLock_; // held for a copy only, never across drawing
	PreviewOverlay overlay_;
};

} // namespace getup::obs
