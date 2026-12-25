// Direct editing on the native preview: selection by click, move, resize handles and snapping. The math is
// getup::Geometry (unit-tested without a GPU); the outline, handles and guides are drawn by Preview in the display.
#include "PreviewHost.h"
#include "StudioController.h"

#include <QtCore/qnamespace.h>

#include <algorithm>
#include <cmath>

using namespace getup;
using namespace getup::obs;

namespace {
constexpr float kHandlePx = 8.0f; // pick radius around a handle, in device pixels at scale 1
constexpr float kSnapPx = 8.0f;   // snap distance, same unit

bool unrotated(const ItemTransform &t)
{
	const float r = std::fabs(std::fmod(t.rotation, 360.0f));
	return r < 0.01f || r > 359.99f;
}

bool sizeKnown(const ItemInfo &i) { return i.sourceWidth > 0 && i.sourceHeight > 0; }

Qt::CursorShape cursorFor(Handle h)
{
	switch (h) {
	case Handle::TopLeft:
	case Handle::BottomRight: return Qt::SizeFDiagCursor;
	case Handle::TopRight:
	case Handle::BottomLeft: return Qt::SizeBDiagCursor;
	case Handle::Top:
	case Handle::Bottom: return Qt::SizeVerCursor;
	case Handle::Left:
	case Handle::Right: return Qt::SizeHorCursor;
	default: return Qt::ArrowCursor;
	}
}
} // namespace

void StudioController::updateOverlay(const std::vector<Guide> *guides)
{
	if (guides)
		guides_ = *guides;
	else if (!drag_.active)
		guides_.clear(); // a refresh in the middle of a drag keeps the guides of the last move
	PreviewOverlay shown[2]; // as edit_
	PreviewOverlay &o = shown[editVertical_];
	const ItemInfo item = studio_ && !selected_.empty() ? studio_->itemInfo(selected_) : ItemInfo{};
	if (!item.id.empty() && sizeKnown(item)) {
		o.active = true;
		std::copy(std::begin(item.corners), std::end(item.corners), std::begin(o.corners));
		o.handles = !item.locked && unrotated(item.transform);
		o.guides = guides_;
	}
	if (appearance_["tiktokZones"].toBool()) {
		// TikTok publishes no figures for LIVE. These are what guides about it agree on: the name of the channel above, the chat in the lower third.
		const float w = kVerticalWidth, h = kVerticalHeight;
		shown[1].zones = {{0, 0, w, 220}, {0, h * 2 / 3, w, h / 3}};
	}
	for (const bool v : {false, true})
		if (edit_[v].display)
			edit_[v].display->setOverlay(shown[v]);
}

void StudioController::beginDrag(const ItemInfo &item, Handle handle, Point at)
{
	drag_ = {};
	drag_.active = true;
	drag_.item = item.id;
	drag_.start = item.transform;
	drag_.startBox = boundsOf(item.corners);
	drag_.handle = handle;
	drag_.startPoint = at;
	drag_.cropW = int(item.sourceWidth) - item.transform.cropLeft - item.transform.cropRight;
	drag_.cropH = int(item.sourceHeight) - item.transform.cropTop - item.transform.cropBottom;
	drag_.targets = editVertical_ ? canvasTargets(kVerticalWidth, kVerticalHeight) : canvasTargets(float(runtime_->config().width), float(runtime_->config().height));
	for (const ItemInfo &other : studio_->scene(shownScene()).items)
		if (other.id != item.id && other.visible && sizeKnown(other))
			addBoxTargets(drag_.targets, boundsOf(other.corners));
}

void StudioController::previewPress(double px, double py, int mods)
{
	Q_UNUSED(mods)
	Preview *preview = edit_[editVertical_].display.get();
	if (!studio_ || !preview)
		return;
	const PreviewFit fit = preview->fit();
	if (fit.scale <= 0)
		return;
	const CanvasPoint cp = preview->toCanvasUnclipped(float(px), float(py));
	const Point at{cp.x, cp.y};
	drag_ = {};

	// A handle of the selected item wins over whatever lies under it.
	if (!selected_.empty()) {
		const ItemInfo sel = studio_->itemInfo(selected_);
		if (!sel.id.empty() && !sel.locked && sizeKnown(sel) && unrotated(sel.transform)) {
			const Handle h = hitHandle(boundsOf(sel.corners), at, kHandlePx * preview->uiScale() / fit.scale);
			if (h != Handle::None)
				return beginDrag(sel, h, at);
		}
	}
	// Otherwise the topmost visible item under the pointer.
	const ItemInfo *hit = nullptr;
	const std::vector<ItemInfo> items = studio_->scene(shownScene()).items;
	for (auto it = items.rbegin(); it != items.rend(); ++it)
		if (it->visible && sizeKnown(*it) && quadContains(it->corners, at)) {
			hit = &*it;
			break;
		}
	if (!hit)
		return selectItem(QString()); // empty space deselects
	const ItemInfo item = *hit;
	selectItem(QString::fromStdString(item.id));
	if (item.locked) {
		message_ = "The item is locked; unlock it to move or resize it.";
		emit stateChanged();
		return;
	}
	beginDrag(item, Handle::None, at);
}

void StudioController::applyDrag(Point at, int mods)
{
	const Preview *preview = edit_[editVertical_].display.get(); // the drag began there
	const bool snapOn = !(mods & Qt::ControlModifier);
	const PreviewFit fit = preview->fit();
	const float threshold = snapOn && fit.scale > 0 ? kSnapPx * preview->uiScale() / fit.scale : 0.0f;
	ItemTransform t = drag_.start;
	if (drag_.handle == Handle::None) {
		float dx = at.x - drag_.startPoint.x, dy = at.y - drag_.startPoint.y;
		Rect moved = drag_.startBox;
		moved.x += dx;
		moved.y += dy;
		const Snap snap = snapMove(moved, drag_.targets, threshold);
		t.posX += dx + snap.dx;
		t.posY += dy + snap.dy;
	} else {
		const Point target = snapOn ? snapPointer(at, drag_.handle, drag_.targets, threshold) : at;
		const Rect box = resizeBox(drag_.startBox, drag_.handle, target, !(mods & Qt::ShiftModifier), 1.0f);
		const bool flipX = drag_.start.scaleX < 0, flipY = drag_.start.scaleY < 0;
		t.scaleX = float((flipX ? -1.0 : 1.0) * box.w / drag_.cropW);
		t.scaleY = float((flipY ? -1.0 : 1.0) * box.h / drag_.cropH);
		t.posX = flipX ? box.right() : box.x; // a flipped axis is anchored at its far edge
		t.posY = flipY ? box.bottom() : box.y;
	}
	const Status s = studio_->setTransformLive(drag_.item, t);
	if (!s.ok()) { // item gone or locked meanwhile: end the gesture and say why
		drag_.active = false;
		return report(s);
	}
	drag_.moved = true;
	const ItemInfo now = studio_->itemInfo(drag_.item);
	std::vector<Guide> guides;
	if (snapOn)
		guides = alignedGuides(boundsOf(now.corners), drag_.targets, 0.6f);
	updateOverlay(&guides);
	SourceInfo src;
	src.width = now.sourceWidth;
	src.height = now.sourceHeight;
	selection_ = selectionMap(now, src);
	emit selectionChanged(); // the inspector follows the drag; the scene and source lists are not rebuilt
}

void StudioController::previewMove(double px, double py, int mods, bool pressed)
{
	Preview *preview = edit_[editVertical_].display.get();
	if (!studio_ || !preview)
		return;
	const CanvasPoint cp = preview->toCanvasUnclipped(float(px), float(py));
	const Point at{cp.x, cp.y};
	if (drag_.active) {
		if (pressed)
			applyDrag(at, mods);
		return;
	}
	// Hover feedback only for the selected item (cheap): resize cursors over its handles, move cursor over its body.
	Qt::CursorShape shape = Qt::ArrowCursor;
	const PreviewFit fit = preview->fit();
	if (!selected_.empty() && fit.scale > 0) {
		const ItemInfo sel = studio_->itemInfo(selected_);
		if (!sel.id.empty() && !sel.locked && sizeKnown(sel)) {
			const Handle h = unrotated(sel.transform) ? hitHandle(boundsOf(sel.corners), at, kHandlePx * preview->uiScale() / fit.scale) : Handle::None;
			shape = h != Handle::None ? cursorFor(h) : quadContains(sel.corners, at) ? Qt::SizeAllCursor : Qt::ArrowCursor;
		}
	}
	if (edit_[editVertical_].host)
		edit_[editVertical_].host->setPointerCursor(shape);
}

void StudioController::previewRelease(double px, double py, int mods)
{
	Q_UNUSED(px)
	Q_UNUSED(py)
	Q_UNUSED(mods)
	if (!drag_.active)
		return;
	const Drag d = drag_;
	drag_ = {};
	// One undo step for the whole gesture; a click without movement records nothing.
	report(d.moved ? studio_->commitTransform(d.item, d.start) : Status{});
}
