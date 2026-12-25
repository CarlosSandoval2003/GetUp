#include "Geometry.h"

#include <algorithm>
#include <cmath>

namespace getup {

Rect boundsOf(const Point (&c)[4])
{
	float x0 = c[0].x, x1 = c[0].x, y0 = c[0].y, y1 = c[0].y;
	for (const Point &p : c) {
		x0 = std::min(x0, p.x);
		x1 = std::max(x1, p.x);
		y0 = std::min(y0, p.y);
		y1 = std::max(y1, p.y);
	}
	return {x0, y0, x1 - x0, y1 - y0};
}

bool quadContains(const Point (&c)[4], Point p)
{
	// Corner order is 0,1,3,2 around the quad. Inside = the point is on the same side of all four edges (either winding).
	const Point ring[4] = {c[0], c[1], c[3], c[2]};
	bool pos = false, neg = false;
	for (int i = 0; i < 4; ++i) {
		const Point a = ring[i], b = ring[(i + 1) % 4];
		const float cross = (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x);
		pos |= cross > 0;
		neg |= cross < 0;
	}
	return !(pos && neg);
}

Point handlePoint(const Rect &b, Handle h)
{
	const float cx = b.x + b.w / 2, cy = b.y + b.h / 2;
	switch (h) {
	case Handle::TopLeft: return {b.x, b.y};
	case Handle::Top: return {cx, b.y};
	case Handle::TopRight: return {b.right(), b.y};
	case Handle::Right: return {b.right(), cy};
	case Handle::BottomRight: return {b.right(), b.bottom()};
	case Handle::Bottom: return {cx, b.bottom()};
	case Handle::BottomLeft: return {b.x, b.bottom()};
	case Handle::Left: return {b.x, cy};
	default: return {cx, cy};
	}
}

Handle hitHandle(const Rect &box, Point p, float radius)
{
	static const Handle all[] = {Handle::TopLeft, Handle::Top, Handle::TopRight, Handle::Right,
				     Handle::BottomRight, Handle::Bottom, Handle::BottomLeft, Handle::Left};
	Handle best = Handle::None;
	if (p.x > box.x && p.x < box.right() && p.y > box.y && p.y < box.bottom())
		radius = std::min(radius, std::min(box.w, box.h) / 4);
	float bestD = radius * radius;
	for (Handle h : all) {
		const Point q = handlePoint(box, h);
		const float d = (q.x - p.x) * (q.x - p.x) + (q.y - p.y) * (q.y - p.y);
		if (d <= bestD) {
			bestD = d;
			best = h;
		}
	}
	return best;
}

Rect resizeBox(const Rect &s, Handle h, Point p, bool keepAspect, float minSize)
{
	const bool moveL = h == Handle::TopLeft || h == Handle::Left || h == Handle::BottomLeft;
	const bool moveR = h == Handle::TopRight || h == Handle::Right || h == Handle::BottomRight;
	const bool moveT = h == Handle::TopLeft || h == Handle::Top || h == Handle::TopRight;
	const bool moveB = h == Handle::BottomLeft || h == Handle::Bottom || h == Handle::BottomRight;
	if (!(moveL || moveR || moveT || moveB) || s.w <= 0 || s.h <= 0)
		return s;
	// The fixed side: opposite the dragged one.
	const float fx = moveL ? s.right() : s.x, fy = moveT ? s.bottom() : s.y;
	float w = moveL ? fx - p.x : moveR ? p.x - fx : s.w;
	float hgt = moveT ? fy - p.y : moveB ? p.y - fy : s.h;
	w = std::max(w, minSize);
	hgt = std::max(hgt, minSize);
	if (keepAspect && (moveL || moveR) && (moveT || moveB)) { // corner: the larger relative change wins
		const float k = std::max(w / s.w, hgt / s.h);
		w = std::max(s.w * k, minSize);
		hgt = std::max(s.h * k, minSize);
		if (w / s.w < hgt / s.h)
			w = hgt * s.w / s.h;
		else
			hgt = w * s.h / s.w;
	}
	Rect r = s;
	if (moveL) { r.x = fx - w; r.w = w; }
	else if (moveR) { r.w = w; }
	if (moveT) { r.y = fy - hgt; r.h = hgt; }
	else if (moveB) { r.h = hgt; }
	return r;
}

SnapTargets canvasTargets(float w, float h) { return {{0, w / 2, w}, {0, h / 2, h}}; }

void addBoxTargets(SnapTargets &t, const Rect &b)
{
	t.xs.insert(t.xs.end(), {b.x, b.x + b.w / 2, b.right()});
	t.ys.insert(t.ys.end(), {b.y, b.y + b.h / 2, b.bottom()});
}

namespace {
// Smallest shift taking any of `have` onto any of `lines`, only if its magnitude is below `threshold`.
float nearestShift(const float (&have)[3], const std::vector<float> &lines, float threshold)
{
	float best = 0, bestAbs = threshold;
	for (float v : have)
		for (float l : lines) {
			const float d = l - v;
			if (std::fabs(d) < bestAbs) {
				bestAbs = std::fabs(d);
				best = d;
			}
		}
	return best;
}

float snapOne(float v, const std::vector<float> &lines, float threshold)
{
	const float have[3] = {v, v, v};
	return v + nearestShift(have, lines, threshold);
}
} // namespace

Snap snapMove(const Rect &b, const SnapTargets &t, float threshold)
{
	const float xs[3] = {b.x, b.x + b.w / 2, b.right()}, ys[3] = {b.y, b.y + b.h / 2, b.bottom()};
	return {nearestShift(xs, t.xs, threshold), nearestShift(ys, t.ys, threshold)};
}

Point snapPointer(Point p, Handle h, const SnapTargets &t, float threshold)
{
	const bool x = h == Handle::TopLeft || h == Handle::Left || h == Handle::BottomLeft || h == Handle::TopRight || h == Handle::Right ||
		       h == Handle::BottomRight;
	const bool y = h == Handle::TopLeft || h == Handle::Top || h == Handle::TopRight || h == Handle::BottomLeft || h == Handle::Bottom ||
		       h == Handle::BottomRight;
	return {x ? snapOne(p.x, t.xs, threshold) : p.x, y ? snapOne(p.y, t.ys, threshold) : p.y};
}

Placement placeIn(int w, int h, const Rect &box, bool fill)
{
	Placement p;
	const float sx = box.w / w, sy = box.h / h;
	p.scale = fill ? std::max(sx, sy) : std::min(sx, sy);
	if (fill) { // rounded down: one pixel too many is not seen, a gap is
		p.cutX = std::max(0, int((w - box.w / p.scale) / 2));
		p.cutY = std::max(0, int((h - box.h / p.scale) / 2));
	}
	p.x = box.x + (box.w - (w - 2 * p.cutX) * p.scale) / 2;
	p.y = box.y + (box.h - (h - 2 * p.cutY) * p.scale) / 2;
	return p;
}

std::vector<Guide> alignedGuides(const Rect &b, const SnapTargets &t, float eps)
{
	std::vector<Guide> out;
	auto add = [&](bool vertical, float v, const std::vector<float> &lines) {
		for (float l : lines)
			if (std::fabs(l - v) <= eps &&
			    std::none_of(out.begin(), out.end(), [&](const Guide &g) { return g.vertical == vertical && std::fabs(g.at - l) < 1e-3f; }))
				out.push_back({vertical, l});
	};
	for (float v : {b.x, b.x + b.w / 2, b.right()})
		add(true, v, t.xs);
	for (float v : {b.y, b.y + b.h / 2, b.bottom()})
		add(false, v, t.ys);
	return out;
}

} // namespace getup
