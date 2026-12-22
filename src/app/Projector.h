#pragma once
#include "Preview.h"

#include <QString>
#include <QWindow>

#include <memory>

namespace getup::obs {
class ObsRuntime;
}

// A separate top-level window that shows the program (sceneId empty) or one scene through its own libobs display, windowed or
// fullscreen (F11 toggles, Esc leaves fullscreen). The display is created when the window is shown and destroyed before
// the window closes. Owner (GUI) thread, like every engine call.
class Projector : public QWindow {
	Q_OBJECT
public:
	Projector(getup::obs::ObsRuntime &runtime, QString sceneId, const QString &title, bool fullscreen, QScreen *screen);
	~Projector() override;
	const QString &sceneId() const { return sceneId_; }
	getup::obs::Preview *display() const { return display_.get(); }
	bool ready() const { return bool(display_); }
	void toggleFullscreen();
	QString error() const { return error_; }

signals:
	void closed(Projector *self);

protected:
	bool event(QEvent *e) override;
	void resizeEvent(QResizeEvent *e) override;
	void keyPressEvent(QKeyEvent *e) override;

private:
	void ensureDisplay();
	void dropDisplay();

	getup::obs::ObsRuntime &rt_;
	QString sceneId_, error_;
	std::unique_ptr<getup::obs::Preview> display_;
};
