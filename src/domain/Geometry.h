#pragma once
#include <vector>

// Pure 2D geometry for editing items on the preview: no libobs, no Qt, so it can be tested without a GPU.
// All values are canvas pixels unless a parameter says otherwise.
namespace getup {

struct Point {
	float x = 0, y = 0;
};

struct Rect {
	float x = 0, y = 0, w = 0, h = 0;
	float right() const { return x + w; }
	float bottom() const { return y + h; }
	Point center() const { return {x + w / 2, y + h / 2}; }
};

// Corners are the unit square's (0,0), (1,0), (0,1), (1,1) through the item's transform.
Rect boundsOf(const Point (&corners)[4]);
bool quadContains(const Point (&corners)[4], Point p); // works for rotated and flipped items

enum class Handle { None, TopLeft, Top, TopRight, Right, BottomRight, Bottom, BottomLeft, Left };
Point handlePoint(const Rect &box, Handle h);
// The handle of `box` nearest to p within `radius`, or None. Inside a small box they reach less, so its middle can still be dragged.
Handle hitHandle(const Rect &box, Point p, float radius);
// `box` after dragging handle `h` to `pointer`: the opposite edge or corner stays put, an edge handle moves one axis, a corner
// keeps the start aspect ratio when keepAspect. A side never gets smaller than minSize (no accidental mirroring).
Rect resizeBox(const Rect &start, Handle h, Point pointer, bool keepAspect, float minSize);

// Lines items snap to: the canvas edges and center plus every other item's edges and center.
struct SnapTargets {
	std::vector<float> xs, ys;
};
SnapTargets canvasTargets(float canvasW, float canvasH);
void addBoxTargets(SnapTargets &t, const Rect &box);

struct Snap {
	float dx = 0, dy = 0; // add to the box to land on the nearest target in each axis (0 when nothing is within threshold)
};
// Move: the box's left/center/right (top/center/bottom) against the targets, nearest wins.
Snap snapMove(const Rect &box, const SnapTargets &t, float threshold);
// Resize: snaps the pointer coordinate of the axes `h` moves.
Point snapPointer(Point pointer, Handle h, const SnapTargets &t, float threshold);

// A picture of w x h in the middle of `box`: whole, or filling all of it with what does not fit cut off on both sides.
struct Placement {
	float scale = 1, x = 0, y = 0; // where its top-left corner goes
	int cutX = 0, cutY = 0;        // picture pixels cut from EACH side
};
Placement placeIn(int w, int h, const Rect &box, bool fill);

struct Guide {
	bool vertical = true; // a vertical line at x = at, else a horizontal line at y = at
	float at = 0;
};
// Target lines the box currently sits on (within eps), for drawing the alignment guides.
std::vector<Guide> alignedGuides(const Rect &box, const SnapTargets &t, float eps);

} // namespace getup
