#include "Projector.h"

#include <QCloseEvent>
#include <QKeyEvent>
#include <QResizeEvent>
#include <QScreen>

Projector::Projector(getup::obs::ObsRuntime &runtime, QString sceneId, const QString &title, bool fullscreen, QScreen *screen)
	: rt_(runtime), sceneId_(std::move(sceneId))
{
	setTitle(title);
	setFlags(Qt::Window);
	if (screen)
		setScreen(screen);
	resize(960, 540);
	create();
	if (fullscreen)
		showFullScreen();
	else
		show();
	ensureDisplay();
}

Projector::~Projector() { dropDisplay(); }

void Projector::ensureDisplay()
{
	if (display_ || !isVisible())
		return;
	const QSize px = size() * devicePixelRatio();
	if (px.isEmpty())
		return;
	auto p = getup::obs::Preview::create(rt_, reinterpret_cast<void *>(winId()), uint32_t(px.width()), uint32_t(px.height()));
	if (!p) {
		error_ = QString::fromStdString(p.error.message);
		return;
	}
	display_ = std::move(*p.value);
	display_->setUiScale(float(devicePixelRatio()));
	error_.clear();
}

void Projector::dropDisplay() { display_.reset(); } // before the HWND goes

void Projector::toggleFullscreen()
{
	if (visibility() == QWindow::FullScreen)
		showNormal();
	else
		showFullScreen();
}

bool Projector::event(QEvent *e)
{
	if (e->type() == QEvent::Close) {
		dropDisplay();
		emit closed(this);
	} else if (e->type() == QEvent::Expose || e->type() == QEvent::Show) {
		ensureDisplay();
	} else if (e->type() == QEvent::WindowStateChange || e->type() == QEvent::Hide) {
		if (display_)
			display_->setEnabled(isVisible() && visibility() != QWindow::Minimized);
	}
	return QWindow::event(e);
}

void Projector::resizeEvent(QResizeEvent *e)
{
	QWindow::resizeEvent(e);
	const QSize px = e->size() * devicePixelRatio();
	if (display_ && !px.isEmpty())
		display_->resize(uint32_t(px.width()), uint32_t(px.height()));
}

void Projector::keyPressEvent(QKeyEvent *e)
{
	if (e->key() == Qt::Key_F11 || (e->key() == Qt::Key_Escape && visibility() == QWindow::FullScreen))
		toggleFullscreen();
	else
		QWindow::keyPressEvent(e);
}
