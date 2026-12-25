#include "PreviewHost.h"

#include <QMouseEvent>
#include <QQuickWindow>

PreviewHost::PreviewHost(QQuickItem *parent) : QQuickItem(parent)
{
	setFlag(ItemHasContents, false);
}

PreviewHost::~PreviewHost() { detach(); }

quintptr PreviewHost::nativeHandle() const { return child_ ? quintptr(child_->winId()) : 0; }

QSize PreviewHost::physicalSize() const
{
	return child_ ? child_->size() * child_->devicePixelRatio() : QSize();
}

qreal PreviewHost::pixelRatio() const { return child_ ? child_->devicePixelRatio() : 1.0; }

void PreviewHost::setPointerCursor(Qt::CursorShape shape)
{
	if (child_)
		child_->setCursor(shape);
}

bool PreviewHost::eventFilter(QObject *watched, QEvent *event)
{
	if (watched != child_)
		return QQuickItem::eventFilter(watched, event);
	switch (event->type()) {
	case QEvent::MouseButtonPress:
	case QEvent::MouseMove:
	case QEvent::MouseButtonRelease: {
		auto *e = static_cast<QMouseEvent *>(event);
		const qreal r = child_->devicePixelRatio();
		const QPointF p = e->position() * r;
		const int mods = int(e->modifiers());
		if (event->type() == QEvent::MouseMove)
			emit pointerMoved(p.x(), p.y(), mods, e->buttons() & Qt::LeftButton);
		else if (e->button() == Qt::LeftButton)
			event->type() == QEvent::MouseButtonPress ? emit pointerPressed(p.x(), p.y(), mods) : emit pointerReleased(p.x(), p.y(), mods);
		else if (e->button() == Qt::RightButton && event->type() == QEvent::MouseButtonRelease) {
			emit pointerPressed(p.x(), p.y(), mods);
			emit pointerReleased(p.x(), p.y(), mods);
			emit menuRequested(e->position().x(), e->position().y());
		}
		return true;
	}
	default:
		return false;
	}
}

void PreviewHost::itemChange(ItemChange change, const ItemChangeData &data)
{
	if (change == ItemSceneChange) {
		detach();
		if (data.window)
			attach(data.window);
	} else if (change == ItemVisibleHasChanged) {
		sync();
	}
	QQuickItem::itemChange(change, data);
}

void PreviewHost::geometryChange(const QRectF &n, const QRectF &o)
{
	QQuickItem::geometryChange(n, o);
	sync();
}

void PreviewHost::attach(QQuickWindow *w)
{
	host_ = w;
	child_ = new QWindow;
	child_->setFlags(Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus); // pointer only: keyboard shortcuts stay with the main window
	child_->setParent(w); // native child HWND of the Qt Quick window
	child_->installEventFilter(this); // pointer input for the editing overlay
	child_->create();
	// Parents can move without this item's own geometry changing (scrolling, layout): re-sync each frame. afterAnimating runs
	// before layouts are polished, so frameSwapped (after polish and render) catches what that pass moved.
	connect(w, &QQuickWindow::afterAnimating, this, &PreviewHost::sync);
	connect(w, &QQuickWindow::frameSwapped, this, &PreviewHost::sync);
	connect(w, &QWindow::visibilityChanged, this, &PreviewHost::sync);
	sync();
}

void PreviewHost::detach()
{
	if (!child_)
		return;
	if (readyEmitted_) {
		if (surfaceVisible_) {
			surfaceVisible_ = false;
			emit surfaceVisibleChanged(false);
		}
		emit surfaceAboutToBeDestroyed(); // owner drops its display before the HWND disappears
		readyEmitted_ = false;
	}
	if (host_)
		disconnect(host_, nullptr, this, nullptr);
	delete child_;
	child_ = nullptr;
	host_ = nullptr;
	lastRect_ = {};
	lastPixels_ = {};
}

void PreviewHost::sync()
{
	if (!child_ || !host_)
		return;
	const QRect rect = QRectF(mapToScene(QPointF(0, 0)), size()).toAlignedRect();
	const bool visible = isVisible() && !rect.isEmpty() && host_->isVisible() && host_->visibility() != QWindow::Minimized;

	if (rect != lastRect_) {
		lastRect_ = rect;
		child_->setGeometry(rect);
		child_->setTitle(title_);
	}
	if (child_->isVisible() != visible)
		child_->setVisible(visible);

	const QSize px = physicalSize();
	if (visible && !px.isEmpty() && px != lastPixels_) {
		lastPixels_ = px;
		if (!readyEmitted_) {
			readyEmitted_ = true;
			emit surfaceReady(nativeHandle(), px.width(), px.height());
		} else {
			emit surfaceResized(px.width(), px.height());
		}
	}
	if (visible != surfaceVisible_) {
		surfaceVisible_ = visible;
		emit surfaceVisibleChanged(visible);
	}
}
