// Pure geometry used by the preview editor: hit tests, resize, snapping. No GPU, no libobs.
#include "Geometry.h"

#include <cmath>
#include <cstdio>

using namespace getup;

static int failures = 0;
#define CHECK(cond, ...)                                                          \
	do {                                                                      \
		if (!(cond)) {                                                    \
			++failures;                                               \
			std::fprintf(stderr, "FAIL line %d: %s  ", __LINE__, #cond); \
			std::fprintf(stderr, "" __VA_ARGS__);                     \
			std::fprintf(stderr, "\n");                               \
		}                                                                 \
	} while (0)

static bool eq(float a, float b) { return std::fabs(a - b) < 1e-3f; }
static bool eq(const Rect &r, float x, float y, float w, float h) { return eq(r.x, x) && eq(r.y, y) && eq(r.w, w) && eq(r.h, h); }

int main()
{
	const Rect box{100, 50, 400, 200};

	// bounds and containment, incl. a rotated and a mirrored quad
	{
		const Point q[4] = {{100, 50}, {500, 50}, {100, 250}, {500, 250}};
		CHECK(eq(boundsOf(q), 100, 50, 400, 200), "bounds");
		CHECK(quadContains(q, {300, 150}) && !quadContains(q, {99, 150}) && !quadContains(q, {300, 251}), "axis aligned containment");
		const Point mirrored[4] = {{500, 50}, {100, 50}, {500, 250}, {100, 250}}; // flipped horizontally
		CHECK(quadContains(mirrored, {300, 150}) && !quadContains(mirrored, {501, 150}), "mirrored quad");
		const Point diamond[4] = {{300, 0}, {400, 100}, {200, 100}, {300, 200}}; // rotated 45 degrees
		CHECK(quadContains(diamond, {300, 100}) && !quadContains(diamond, {210, 20}), "rotated quad: the AABB corner is outside");
	}

	// handles
	{
		CHECK(hitHandle(box, {100, 50}, 8) == Handle::TopLeft && hitHandle(box, {503, 252}, 8) == Handle::BottomRight, "corners");
		CHECK(hitHandle(box, {300, 48}, 8) == Handle::Top && hitHandle(box, {98, 150}, 8) == Handle::Left, "edges");
		CHECK(hitHandle(box, {300, 150}, 8) == Handle::None && hitHandle(box, {300, 70}, 8) == Handle::None, "body and far from handles");
		// a tiny box: the nearest handle wins, not the first
		const Rect tiny{0, 0, 6, 6};
		CHECK(hitHandle(tiny, {5, 5}, 8) == Handle::BottomRight, "nearest handle on a tiny box");
		CHECK(hitHandle(tiny, {3, 3}, 8) == Handle::None && hitHandle(tiny, {9, 9}, 8) == Handle::BottomRight, "its middle moves it, and around it the handles are as big as ever");
	}

	// resize: the opposite side stays, corners keep the aspect, nothing flips
	{
		CHECK(eq(resizeBox(box, Handle::Right, {700, 999}, true, 1), 100, 50, 600, 200), "right edge moves x only");
		CHECK(eq(resizeBox(box, Handle::Top, {0, 0}, true, 1), 100, 0, 400, 250), "top edge moves y only, bottom fixed");
		CHECK(eq(resizeBox(box, Handle::Left, {0, 0}, true, 1), 0, 50, 500, 200), "left edge keeps the right side");
		const Rect c = resizeBox(box, Handle::BottomRight, {700, 350}, true, 1); // +50% wide, +50% tall
		CHECK(eq(c, 100, 50, 600, 300), "corner scales uniformly");
		const Rect d = resizeBox(box, Handle::BottomRight, {700, 150}, true, 1); // wider but shorter: the larger change wins
		CHECK(eq(d.w / d.h, 2.0f) && eq(d.x, 100) && eq(d.y, 50) && eq(d.w, 600), "aspect kept, larger relative change wins");
		const Rect e = resizeBox(box, Handle::TopLeft, {0, 0}, true, 1);
		CHECK(eq(e.right(), 500) && eq(e.bottom(), 250) && eq(e.w / e.h, 2.0f), "top-left keeps bottom-right fixed");
		const Rect f = resizeBox(box, Handle::BottomRight, {700, 350}, false, 1); // free
		CHECK(eq(f, 100, 50, 600, 300), "free corner");
		const Rect g = resizeBox(box, Handle::BottomRight, {700, 100}, false, 1);
		CHECK(eq(g, 100, 50, 600, 50), "free corner changes the ratio");
		const Rect h = resizeBox(box, Handle::Right, {20, 0}, true, 4); // dragged past the left edge
		CHECK(eq(h.w, 4) && eq(h.x, 100) && h.w > 0, "never smaller than the minimum, never mirrored");
		CHECK(eq(resizeBox(box, Handle::None, {0, 0}, true, 1), 100, 50, 400, 200), "no handle = unchanged");
	}

	// snapping
	{
		SnapTargets t = canvasTargets(1920, 1080);
		addBoxTargets(t, Rect{800, 400, 100, 100});
		CHECK(t.xs.size() == 6 && t.ys.size() == 6, "targets");
		// left edge 4 px off the canvas edge: snaps to 0
		Snap s = snapMove(Rect{4, 300, 200, 100}, t, 8);
		CHECK(eq(s.dx, -4), "snap left edge to the canvas, dx=%g", s.dx);
		// center within threshold of the canvas center
		s = snapMove(Rect{860, 300, 200, 100}, t, 8); // center x = 960
		CHECK(eq(s.dx, 0) && eq(s.dy, 0), "already aligned");
		s = snapMove(Rect{864, 700, 200, 100}, t, 8); // x center 964 -> 960; y 700..800 is far from every line
		CHECK(eq(s.dx, -4) && eq(s.dy, 0), "x snaps, y out of reach: %g %g", s.dx, s.dy);
		// nearest of several candidates wins: right edge 1918 (2 from canvas right 1920)
		s = snapMove(Rect{1718, 300, 200, 100}, t, 8);
		CHECK(eq(s.dx, 2), "right edge to canvas right");
		// another item's edge
		s = snapMove(Rect{903, 600, 50, 50}, t, 8); // left 903 -> other's right edge 900
		CHECK(eq(s.dx, -3), "snap to another item's edge: %g", s.dx);
		CHECK(eq(snapMove(Rect{100, 100, 50, 50}, t, 8).dx, 0) && eq(snapMove(Rect{100, 100, 50, 50}, t, 8).dy, 0), "nothing near");
		CHECK(eq(snapMove(Rect{4, 4, 50, 50}, t, 0).dx, 0), "threshold 0 disables snapping");

		const Point p = snapPointer({1915, 500}, Handle::Right, t, 8);
		CHECK(eq(p.x, 1920) && eq(p.y, 500), "edge handle snaps its own axis only");
		const Point q = snapPointer({1915, 1077}, Handle::BottomRight, t, 8);
		CHECK(eq(q.x, 1920) && eq(q.y, 1080), "corner snaps both axes");

		const auto g = alignedGuides(Rect{0, 200, 100, 100}, t, 0.5f);
		bool v0 = false;
		for (const Guide &x : g)
			v0 |= x.vertical && eq(x.at, 0);
		CHECK(v0 && g.size() == 1, "guide at x=0 only (got %zu)", g.size());
		CHECK(alignedGuides(Rect{3, 200, 100, 100}, t, 0.5f).empty(), "not aligned, no guide");
		CHECK(alignedGuides(Rect{910, 490, 100, 100}, t, 0.5f).size() == 2, "centered both ways: two guides");
	}

	{ // a picture in a box: whole, or filling it
		Placement p = placeIn(1920, 1080, Rect{0, 640, 1080, 640}, false);
		CHECK(eq(p.scale, 0.5625f) && eq(p.x, 0) && eq(p.y, 656.25f) && p.cutX == 0 && p.cutY == 0, "whole: %g at %g,%g", p.scale, p.x, p.y);
		p = placeIn(1920, 1080, Rect{0, 0, 1080, 1920}, true); // 607.5 of the 1920 columns fit: 656 cut on each side leave 608
		CHECK(p.cutX == 656 && p.cutY == 0 && p.x <= 0 && p.x > -2 && eq(p.y, 0), "filled: cut %d,%d at %g,%g", p.cutX, p.cutY, p.x, p.y);
		p = placeIn(1080, 1920, Rect{0, 0, 1080, 640}, true);
		CHECK(p.cutX == 0 && p.cutY == 640 && eq(p.scale, 1) && eq(p.y, 0), "a tall one loses its top and bottom: cut %d,%d", p.cutX, p.cutY);
		p = placeIn(1080, 640, Rect{0, 0, 1080, 640}, true);
		CHECK(p.cutX == 0 && p.cutY == 0 && eq(p.scale, 1), "the same shape is not cut");
	}

	if (failures) {
		std::fprintf(stderr, "%d failure(s)\n", failures);
		return 1;
	}
	std::printf("geometry_test: all passed\n");
	return 0;
}
