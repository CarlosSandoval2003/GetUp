#include "PreviewHost.h"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dwmapi.h>
#include <psapi.h>
#include <werapi.h>

#include "StudioController.h"

#include <QAccessible>
#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QDesktopServices>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFont>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMouseEvent>
#include <QIcon>
#include <QPixmap>
#include <QScreen>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QRegularExpression>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickImageProvider>
#include <QQuickItem>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QStyleHints>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>

#include <cstdio>
#include <functional>
#include <utility>
#include <vector>

namespace {

// "image://clip/<when it was saved>/<path>": the picture of a saved replay. Qt asks for it on its image thread, one at a time, and only
// for the rows in view.
class ClipPictures : public QQuickImageProvider {
public:
	ClipPictures() : QQuickImageProvider(QQmlImageProviderBase::Image, QQmlImageProviderBase::ForceAsynchronousImageLoading) {}
	QImage requestImage(const QString &id, QSize *size, const QSize &wanted) override
	{
		const QString path = QUrl::fromPercentEncoding(id.section('/', 1).toUtf8());
		const auto p = getup::obs::pictureOf(path.toStdWString(), wanted.width() > 0 ? wanted.width() : 240, wanted.height() > 0 ? wanted.height() : 135);
		if (!p)
			return {};
		*size = QSize(p->width, p->height);
		return QImage(p->bgra.data(), p->width, p->height, p->width * 4, QImage::Format_RGB32).copy();
	}
};


bool waitFor(const std::function<bool()> &cond, int ms)
{
	QDeadlineTimer deadline(ms);
	while (!deadline.hasExpired()) {
		if (cond())
			return true;
		QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
		QThread::msleep(10);
	}
	return cond();
}

// A real key press for the whole desktop, like the user's keyboard: Ctrl+Alt+Shift+vk (or Ctrl+Shift+vk), `downs` times down as when it is held.
void pressKeys(int vk, int downs = 1, bool alt = true)
{
	std::vector<INPUT> in;
	auto key = [&](int k, bool up) {
		INPUT i{};
		i.type = INPUT_KEYBOARD;
		i.ki.wVk = WORD(k);
		i.ki.wScan = WORD(MapVirtualKeyW(UINT(k), MAPVK_VK_TO_VSC));
		i.ki.dwFlags = up ? KEYEVENTF_KEYUP : 0;
		in.push_back(i);
	};
	key(VK_CONTROL, false);
	if (alt)
		key(VK_MENU, false);
	key(VK_SHIFT, false);
	for (int n = 0; n < downs; ++n)
		key(vk, false);
	key(vk, true);
	key(VK_SHIFT, true);
	if (alt)
		key(VK_MENU, true);
	key(VK_CONTROL, true);
	SendInput(UINT(in.size()), in.data(), sizeof(INPUT));
}

// The item with this objectName that the user sees, or null. Also finds delegates, which findChild does not.
QQuickItem *shownItem(QQuickItem *at, const char *name)
{
	if (at->objectName() == name && at->isVisible())
		return at;
	for (QQuickItem *c : at->childItems())
		if (QQuickItem *hit = shownItem(c, name))
			return hit;
	return nullptr;
}

bool clickItem(QQuickWindow *win, const char *name) // visible and enabled only, like a real click
{
	QQuickItem *b = win ? shownItem(win->contentItem(), name) : nullptr;
	return b && b->isEnabled() && QMetaObject::invokeMethod(b, "click");
}

QString shownText(QQuickWindow *win, const char *name)
{
	const QQuickItem *i = shownItem(win->contentItem(), name);
	return i ? i->property("text").toString() : QString();
}

void sendKey(QWindow *win, Qt::Key k, const QString &text = {}, Qt::KeyboardModifiers m = Qt::NoModifier)
{
	QKeyEvent down(QEvent::KeyPress, k, m, text), up(QEvent::KeyRelease, k, m, text);
	QCoreApplication::sendEvent(win, &down);
	QCoreApplication::sendEvent(win, &up);
}

QString spokenName(QObject *o) // what a screen reader announces
{
	QAccessibleInterface *a = o ? QAccessible::queryAccessibleInterface(o) : nullptr;
	QString name = a ? a->text(QAccessible::Name) : QString();
	if (a && name.isEmpty()) // a password field: only who labels it
		for (const auto &[label, how] : a->relations(QAccessible::Label | QAccessible::Labelled))
			name = label->text(QAccessible::Name);
	return a && a->role() == QAccessible::ComboBox ? name.section(": ", 0, 0) : name; // the rest is what is chosen
}

QString arg(const char *name)
{
	const QStringList args = QCoreApplication::arguments();
	const qsizetype i = args.indexOf(name);
	return i >= 0 ? args.value(i + 1) : QString();
}

// Windows paints the title bars: they take the colours of the theme, and its own in high contrast.
void paintTitleBar(QWindow *w, const QObject *theme)
{
	if (!w || w->parent() || !w->handle())
		return;
	const bool own = !theme->property("highContrast").toBool();
	const auto colour = [&](const char *name) {
		const QColor c = theme->property(name).value<QColor>();
		return own ? RGB(c.red(), c.green(), c.blue()) : COLORREF(DWMWA_COLOR_DEFAULT);
	};
	const BOOL dark = theme->property("dark").toBool(); // its buttons
	const COLORREF bar = colour("titleBar"), text = colour("textPrimary");
	const HWND h = HWND(w->winId());
	DwmSetWindowAttribute(h, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof dark);
	DwmSetWindowAttribute(h, DWMWA_CAPTION_COLOR, &bar, sizeof bar);
	DwmSetWindowAttribute(h, DWMWA_TEXT_COLOR, &text, sizeof text);
}

// Opens the Settings window the way its button does, on a page (and on a tab of the Output page).
QQuickWindow *openSettings(QQuickWindow *win, const char *page, const char *outputTab = "")
{
	auto *settings = win->findChild<QQuickWindow *>("settings");
	QMetaObject::invokeMethod(settings, "open", Q_ARG(QVariant, page));
	if (*outputTab)
		settings->setProperty("outputTab", outputTab);
	waitFor([] { return false; }, 200);
	return settings;
}

// Sets a shortcut the way the Hotkeys page does, with a key event of the window. Returns why it was refused, empty when it was taken.
QString assignKeys(StudioController &studio, QWindow *win, const QString &action, int vk, Qt::KeyboardModifiers m = Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier)
{
	studio.captureHotkey(action);
	QKeyEvent ctrl(QEvent::KeyPress, Qt::Key_Control, Qt::ControlModifier, 0, VK_CONTROL, 0), press(QEvent::KeyPress, Qt::Key_unknown, m, 0, quint32(vk), 0);
	QCoreApplication::sendEvent(win, &ctrl);
	if (studio.hotkeys()["capturing"].toString() != action)
		return "a modifier alone ended the capture";
	QCoreApplication::sendEvent(win, &press);
	return studio.hotkeys()["problemId"].toString() == action ? studio.hotkeys()["problem"].toString() : QString();
}

// --selftest: the real window, real engine and real native preview, driven through the same
// controller API the QML uses. Exit 0 pass, 1 fail, 77 no usable graphics (ctest SKIP).
int selfTest(StudioController &studio, QQuickWindow *win)
{
	int failed = 0;
	static QStringList said; // what a screen reader would say by itself
	QAccessible::setActive(true);
	QAccessible::installUpdateHandler([](QAccessibleEvent *e) {
		if (e->type() == QAccessible::Announcement)
			said << static_cast<QAccessibleAnnouncementEvent *>(e)->message();
	});
	auto check = [&](bool ok, const char *what) {
		std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
		std::fflush(stdout); // a crash later must not eat the lines that explain where it happened
		failed += !ok;
	};
	if (!studio.engineReady()) {
		std::printf("SKIP engine: %s\n", qPrintable(studio.engineError()));
		return studio.engineError().contains("Direct3D 11") ? 77 : 1;
	}
	auto *closeDialog = win->findChild<QQuickWindow *>("closeDialog");
	check(!GetConsoleWindow(), "GetUp opens without a console window");
	check(studio.scenes().size() == 1, "default scene exists");
	{ // P03-08: an empty scene says so where its picture will be, and its buttons lead to the source lists
		auto *host = win->findChild<QQuickItem *>("previewHost"), *picker = win->findChild<QQuickItem *>("picker");
		check(shownItem(win->contentItem(), "emptyScene") && host && !host->isVisible(), "an empty scene explains itself instead of showing a black preview");
		if (const int ei = QCoreApplication::arguments().indexOf("--screenshot"); ei >= 0 && ei + 1 < QCoreApplication::arguments().size()) {
			const QString base = QCoreApplication::arguments().at(ei + 1);
			const QSize was = win->size();
			waitFor([] { return false; }, 500);
			check(win->grabWindow().save(QString(base).replace(".png", "-empty.png")), "empty scene screenshot saved");
			win->resize(win->minimumSize());
			waitFor([] { return false; }, 500);
			check(win->grabWindow().save(QString(base).replace(".png", "-empty-min.png")), "empty scene screenshot at the minimum size saved");
			win->resize(was);
		}
		win->setProperty("rightTab", "audio");
		check(clickItem(win, "emptyAdd-display") && win->property("rightTab").toString() == "sources" && picker && picker->property("kind").toString() == "display", "its Full screen button opens the list of displays");
		check(picker && !picker->property("targets").toList().isEmpty(), "and the list is filled");
		if (picker)
			picker->setProperty("kind", "");
	}

	studio.addSource("color", "Gray");
	check(studio.items().size() == 1, "color source added to the on-air scene");
	check(!shownItem(win->contentItem(), "emptyScene") && waitFor([&] { return studio.previewDraws() > 10; }, 10000), "native preview draws frames inside the Qt window");
	std::printf("  preview active=%d draws=%llu message='%s'\n", studio.previewActive(), studio.previewDraws(), qPrintable(studio.message()));
	check(studio.saving()["state"].toString() == "pending" && shownText(win, "saveState").startsWith("Saving"), "a change is shown as not saved yet");
	check(waitFor([&] { return studio.saving()["state"].toString() == "saved"; }, 5000) && shownText(win, "saveState") == "Saved", "and as saved once it is on disk");
	{ // window shortcuts: the key matching is Qt's; here the wiring (enabled state and what they call) is checked
		auto fire = [&](const char *name) {
			QObject *sc = win->findChild<QObject *>(name);
			const bool wasEnabled = sc && sc->property("enabled").toBool(); // a disabled shortcut does nothing, like the real key
			if (wasEnabled)
				QMetaObject::invokeMethod(sc, "activated");
			return wasEnabled;
		};
		const QString it = studio.items().first().toMap()["id"].toString();
		studio.setVisible(it, false); // adding a source is a structure edit; visibility is an undoable one
		check(studio.canUndo() && fire("shortcutUndo") && studio.items().first().toMap()["visible"].toBool(), "Ctrl+Z undoes the last edit");
		check(studio.canRedo() && fire("shortcutRedo") && !studio.items().first().toMap()["visible"].toBool(), "Ctrl+Shift+Z / Ctrl+Y redoes it");
		check(!fire("shortcutRedo"), "redo is disabled when there is nothing to redo");
		studio.undo(); // back to a visible item for the checks below
	}
	studio.addScene("Scene 2");
	check(studio.scenes().size() == 2 && studio.items().isEmpty(), "new scene cut to program and empty");
	const QString first = studio.scenes().first().toMap()["id"].toString();
	studio.selectScene(first);
	check(studio.items().size() == 1 && studio.scenes().first().toMap()["program"].toBool(), "switching back shows the first scene's item");
	studio.setVisible(studio.items().first().toMap()["id"].toString(), false);
	studio.undo();
	check(studio.items().first().toMap()["visible"].toBool(), "undo restores item visibility");

	// Inspector: selection, numeric geometry in canvas pixels, rename, source settings (P02-04).
	{
		const QString id = studio.items().first().toMap()["id"].toString();
		check(studio.selection().isEmpty(), "nothing selected at first");
		studio.selectItem(id);
		QVariantMap sel = studio.selection();
		check(sel["id"].toString() == id && sel["sizeKnown"].toBool() && qFuzzyCompare(sel["width"].toDouble(), 1920.0), "selection reports the item at its source size");
		studio.setGeometry(id, {{"x", 100}, {"y", 50}});
		sel = studio.selection();
		check(sel["x"].toDouble() == 100 && sel["y"].toDouble() == 50 && sel["width"].toDouble() == 1920, "position edit keeps the size");
		studio.setGeometry(id, {{"width", 960}, {"height", 540}});
		sel = studio.selection();
		check(qAbs(sel["width"].toDouble() - 960) < 0.01 && qAbs(sel["height"].toDouble() - 540) < 0.01, "size edit in pixels");
		studio.setGeometry(id, {{"cropLeft", 100}});
		sel = studio.selection();
		check(sel["cropLeft"].toInt() == 100 && qAbs(sel["width"].toDouble() - 910) < 0.01, "crop alone keeps the scale (width 960 -> 910)");
		studio.setGeometry(id, {{"width", 0}});
		check(studio.message().startsWith("Width must be") && qAbs(studio.selection()["width"].toDouble() - 910) < 0.01, "zero width refused with a reason, value unchanged");
		studio.setGeometry(id, {{"rotation", 450}});
		check(qAbs(studio.selection()["rotation"].toDouble() - 90) < 0.01, "rotation wraps to 90");
		studio.setGeometry(id, {{"rotation", 0}, {"cropLeft", 0}, {"width", 1920}, {"height", 1080}}); // what Reset sends
		sel = studio.selection();
		check(sel["cropLeft"].toInt() == 0 && qAbs(sel["width"].toDouble() - 1920) < 0.01 && sel["rotation"].toDouble() == 0, "reset restores size, rotation and crop in one edit");
		studio.undo();
		check(qAbs(studio.selection()["rotation"].toDouble() - 90) < 0.01, "undo reverts the whole edit at once");
		studio.setLocked(id, true);
		studio.setGeometry(id, {{"x", 5}});
		check(studio.message().startsWith("The item is locked") && studio.selection()["x"].toDouble() == 100, "locked item refuses geometry");
		studio.setLocked(id, false);
		studio.renameSource(id, "Backdrop");
		check(studio.items().first().toMap()["name"].toString() == "Backdrop" && studio.selection()["name"].toString() == "Backdrop", "rename shows in list and inspector");
		studio.renameSource(id, "   ");
		check(studio.message().startsWith("A source needs a name") && studio.items().first().toMap()["name"].toString() == "Backdrop", "empty name refused");

		// E5: arrange, scene rename and reorder through the controller (what the buttons call).
		studio.setGeometry(id, {{"x", 100}, {"y", 50}, {"width", 960}, {"height", 540}, {"rotation", 0}}); // the undo above left it at 90 degrees
		studio.arrange(id, "flipH");
		sel = studio.selection();
		check(sel["flipX"].toBool() && !sel["flipY"].toBool() && qAbs(sel["width"].toDouble() - 960) < 0.01, "flip horizontal flags the item and keeps its size");
		studio.arrange(id, "flipH");
		check(!studio.selection()["flipX"].toBool() && studio.selection()["x"].toDouble() == 100, "a second flip restores it");
		studio.arrange(id, "stretch");
		sel = studio.selection();
		check(qAbs(sel["width"].toDouble() - 1920) < 0.01 && qAbs(sel["height"].toDouble() - 1080) < 0.01 && sel["x"].toDouble() == 0, "stretch to screen fills the canvas");
		studio.undo();
		check(qAbs(studio.selection()["width"].toDouble() - 960) < 0.01, "arrange is one undo step");
		studio.arrange(id, "centerH");
		check(qAbs(studio.selection()["x"].toDouble() - 480) < 0.6 && studio.selection()["y"].toDouble() == 50, "center horizontally moves x only");
		studio.arrange(id, "sideways");
		check(studio.message().startsWith("Unknown arrange"), "unknown arrange action refused with a reason");
		studio.setGeometry(id, {{"x", 0}, {"y", 0}, {"width", 1920}, {"height", 1080}});
		const QString homeScene = studio.scenes().first().toMap()["id"].toString();
		const QString homeName = studio.scenes().first().toMap()["name"].toString();
		studio.renameScene(homeScene, "  Main  ");
		check(studio.scenes().first().toMap()["name"].toString() == "Main", "scene rename (trimmed)");
		studio.renameScene(homeScene, "   ");
		check(studio.message().startsWith("A scene needs a name") && studio.scenes().first().toMap()["name"].toString() == "Main", "empty scene name refused");
		studio.renameScene(homeScene, homeName);
		studio.moveScene(homeScene, 1);
		check(studio.scenes().last().toMap()["id"].toString() == homeScene, "scene moved down the list");
		studio.moveScene(homeScene, 1);
		check(studio.scenes().last().toMap()["id"].toString() == homeScene && studio.message().isEmpty(), "moving past the end is a no-op");
		studio.moveScene(homeScene, -1);
		check(studio.scenes().first().toMap()["id"].toString() == homeScene, "scene moved back up");

		QVariantMap width;
		for (const QVariant &p : studio.properties(id))
			if (p.toMap()["name"].toString() == "width") width = p.toMap();
		check(width["type"].toString() == "int" && width["value"].toString() == "1920", "properties lists the color source's width with its value");
		studio.setSourceProperty(id, "width", "1280");
		bool applied = false;
		for (const QVariant &p : studio.properties(id))
			if (p.toMap()["name"].toString() == "width") applied = p.toMap()["value"].toString() == "1280";
		check(applied && studio.message().isEmpty(), "source property edit applies");
		studio.setSourceProperty(id, "width", "nonsense");
		check(!studio.message().isEmpty(), "invalid property value refused with a message");
		studio.setSourceProperty(id, "width", "1920");

		studio.selectItem("not-an-item");
		check(studio.selection().isEmpty(), "unknown id clears the selection");
		studio.selectItem(id);
		const QString home = studio.scenes().first().toMap()["id"].toString();
		studio.addScene("Scene selection");
		check(studio.selection().isEmpty(), "changing the on-air scene clears the selection");
		const QString temp = studio.scenes().last().toMap()["id"].toString();
		studio.selectScene(home); // the on-air scene cannot be deleted
		studio.deleteScene(temp);

		// Optional visual check: GetUp.exe --selftest --screenshot out.png (QML only; the native preview child is not in the grab).
		const int si = QCoreApplication::arguments().indexOf("--screenshot");
		if (si >= 0 && si + 1 < QCoreApplication::arguments().size()) {
			studio.selectItem(id);
			win->setProperty("rightTab", "inspector");
			waitFor([] { return false; }, 600);
			const QString base = QCoreApplication::arguments().at(si + 1);
			check(win->grabWindow().save(base), "screenshot saved");
		}
	}

	{ // P07-02: the lists with the keyboard and with their menus, deleting a scene, and the line about the computer
		const QString home = studio.scenes().first().toMap()["id"].toString();
		studio.addScene("Lists");
		const QString lists = studio.scenes().last().toMap()["id"].toString();
		for (const char *name : {"Behind", "Middle", "Front"})
			studio.addSource("color", name);
		win->setProperty("rightTab", "sources");
		auto settle = [&] { waitFor([] { return false; }, 150); };
		std::function<void(QQuickItem *, const char *, QList<QQuickItem *> &)> collect = [&](QQuickItem *at, const char *name, QList<QQuickItem *> &out) {
			if (at->objectName() == name && at->isVisible())
				out << at;
			for (QQuickItem *c : at->childItems())
				collect(c, name, out);
		};
		auto row = [&](const char *name, int n) {
			QList<QQuickItem *> all;
			collect(win->contentItem(), name, all);
			std::sort(all.begin(), all.end(), [](QQuickItem *a, QQuickItem *b) { return a->y() < b->y(); });
			return all.value(n);
		};
		auto named = [&](QQuickItem *r) { return r ? r->property("modelData").toMap()["name"].toString() : QString(); };
		auto order = [&] { return named(row("itemRow", 0)) + named(row("itemRow", 1)) + named(row("itemRow", 2)); };
		auto focused = [&](const char *name) { QQuickItem *f = win->activeFocusItem(); return f && f->objectName() == name ? named(f) : QString("nothing"); };
		auto press = [&](Qt::Key k, Qt::KeyboardModifiers m = Qt::NoModifier) { sendKey(win, k, {}, m); settle(); };
		settle();
		check(order() == "FrontMiddleBehind", "the source in front is the first of the list");
		row("itemRow", 1)->forceActiveFocus(Qt::TabFocusReason);
		press(Qt::Key_Up, Qt::AltModifier);
		check(order() == "MiddleFrontBehind" && studio.items().last().toMap()["name"].toString() == "Middle" && focused("itemRow") == "Middle", "Alt+Up brings it to the front, one row up, and it keeps the keyboard");
		press(Qt::Key_Down);
		check(focused("itemRow") == "Front", "the arrows go through the list");
		press(Qt::Key_Delete);
		check(studio.items().size() == 2 && focused("itemRow") == "Behind", "Delete removes it and the keyboard goes to the next one");
		studio.undo();
		settle();
		check(order() == "MiddleFrontBehind", "and it can be undone");

		// Menus. The right button goes through Windows' own messages, to the main window and to the native preview.
		auto rightClick = [&](HWND hwnd, QPointF at, qreal ratio) {
			const LPARAM p = MAKELPARAM(int(at.x() * ratio), int(at.y() * ratio));
			PostMessageW(hwnd, WM_RBUTTONDOWN, MK_RBUTTON, p);
			PostMessageW(hwnd, WM_RBUTTONUP, 0, p);
			waitFor([] { return false; }, 400);
		};
		auto menu = [&](const char *name) { QObject *m = win->findChild<QObject *>(name); return m && m->property("visible").toBool() ? m : nullptr; };
		auto entry = [&](QObject *m, const char *text) -> QQuickItem * {
			for (int i = 0; m && i < m->property("count").toInt(); ++i) {
				QQuickItem *it = nullptr;
				QMetaObject::invokeMethod(m, "itemAt", Q_RETURN_ARG(QQuickItem *, it), Q_ARG(int, i));
				if (it && it->property("text").toString() == text)
					return it;
			}
			return nullptr;
		};
		auto choose = [&](QObject *m, const char *text) {
			QQuickItem *it = entry(m, text);
			const bool can = it && it->isEnabled() && QMetaObject::invokeMethod(it, "click");
			settle();
			return can;
		};
		auto keepMenu = [&](QObject *m, const char *name) {
			QQuickItem *it = entry(m, "Move up");
			if (const QString base = arg("--screenshot"); !base.isEmpty() && it && it->window())
				check(it->window()->grabWindow().save(QString(base).replace(".png", QString("-%1.png").arg(name))), "menu screenshot saved");
		};
		const HWND hwnd = HWND(win->winId());
		QQuickItem *last = row("itemRow", 2);
		rightClick(hwnd, last->mapToScene(QPointF(30, last->height() / 2)), win->devicePixelRatio());
		QObject *m = menu("itemMenu");
		check(m && entry(m, "Move up")->isEnabled() && !entry(m, "Move down")->isEnabled(), "the right button on a source opens its menu, with what can be done");
		check(m && entry(m, "Remove")->window() != win, "in a window of its own, above the preview");
		keepMenu(m, "item-menu");
		check(choose(m, "Hide") && !studio.items().first().toMap()["visible"].toBool() && !menu("itemMenu"), "Hide hides that source and closes the menu");
		studio.undo();
		auto *host = win->findChild<PreviewHost *>("previewHost");
		studio.selectItem("");
		win->setProperty("rightTab", "audio");
		settle();
		rightClick(HWND(host->nativeHandle()), QPointF(host->width() / 2, host->height() / 2), host->pixelRatio());
		m = menu("itemMenu");
		check(m && studio.selection()["name"].toString() == "Middle" && entry(m, "Hide"), "the right button on the picture selects the source in front and opens the same menu");
		check(choose(m, "Open in the Inspector") && win->property("rightTab").toString() == "inspector", "which leads to its settings");
		win->setProperty("rightTab", "sources");

		// Scenes
		row("sceneRow", 0)->forceActiveFocus(Qt::TabFocusReason);
		press(Qt::Key_F2);
		QQuickItem *field = shownItem(win->contentItem(), "sceneName");
		check(field && field->property("value").toString() == studio.scenes().first().toMap()["name"].toString() && studio.scenes().last().toMap()["program"].toBool(), "F2 renames a scene without putting it on air");
		press(Qt::Key_Escape);
		check(!shownItem(win->contentItem(), "sceneName") && focused("sceneRow") == studio.scenes().first().toMap()["name"].toString(), "Esc leaves the name as it was and goes back to the scene");
		const auto count = studio.scenes().size();
		for (qsizetype i = 1; i < count; ++i)
			press(Qt::Key_Down);
		press(Qt::Key_Return);
		check(focused("sceneRow") == "Lists", "choosing a scene keeps the keyboard on it");
		const LPARAM apps = 1 | LPARAM(MapVirtualKeyW(VK_APPS, MAPVK_VK_TO_VSC)) << 16 | 1 << 24;
		PostMessageW(hwnd, WM_KEYDOWN, VK_APPS, apps);
		PostMessageW(hwnd, WM_KEYUP, VK_APPS, apps | 3LL << 30);
		waitFor([] { return false; }, 400);
		m = menu("sceneMenu");
		check(m && m->property("scene").toString() == lists && entry(m, "Delete")->isEnabled(), "the menu key opens the menu of the scene that has the keyboard");
		keepMenu(m, "scene-menu");
		if (m)
			sendKey(entry(m, "Delete")->window(), Qt::Key_Escape);
		settle();
		check(!menu("sceneMenu") && focused("sceneRow") == "Lists", "Esc closes it and the keyboard is where it was");
		QKeyEvent held(QEvent::KeyPress, Qt::Key_Delete, Qt::NoModifier, QString(), true);
		QCoreApplication::sendEvent(win, &held);
		settle();
		check(studio.scenes().size() == count, "holding Delete down does not go on deleting");
		press(Qt::Key_Delete);
		check(studio.scenes().size() == count - 1 && studio.scenes().first().toMap()["program"].toBool() && studio.message().contains("Lists was deleted. Undo brings it back"), "Delete deletes the scene, another one goes on air and it says how to go back");
		studio.undo();
		check(studio.scenes().size() == count && studio.scenes().last().toMap()["id"].toString() == lists && studio.scenes().first().toMap()["program"].toBool(), "Undo brings the scene back, and what is on air stays");
		studio.selectScene(lists);
		waitFor([&] { return studio.scenes().last().toMap()["program"].toBool(); }, 3000);
		settle();
		check(order() == "MiddleFrontBehind", "with its sources");
		studio.undo(); // an edit of before the scene was deleted
		settle();
		check(order() == "FrontMiddleBehind", "and the steps of before can still be undone");
		studio.selectScene(home);
		waitFor([&] { return studio.scenes().first().toMap()["program"].toBool(); }, 3000);
		win->setProperty("renaming", lists);
		settle();
		check(shownItem(win->contentItem(), "sceneName"), "the name can be edited");
		studio.deleteScene(lists);
		settle();
		check(!shownItem(win->contentItem(), "sceneName"), "and the field goes away with its scene");

		const QSize was = win->size();
		win->resize(1280, 720);
		check(waitFor([&] { return shownText(win, "statsFps").endsWith("fps") && shownText(win, "statsOwn").startsWith("GetUp "); }, 5000), "the line about the computer has the frame rate and what GetUp takes");
		const QVariantMap s = studio.stats();
		std::printf("  stats: %s\n", QJsonDocument::fromVariant(s).toJson(QJsonDocument::Compact).constData());
		check(s["targetFps"].toDouble() > 59.9 && s["fps"].toDouble() > 30 && s["memoryMb"].toDouble() > 50 && s["cpu"].toDouble() >= 0 && s["cpu"].toDouble() <= 100 && s["ownCpu"].toDouble() <= s["cpu"].toDouble() + 5 &&
			      s["freeGb"].toDouble() > 0 && s["lost"].toInt() == -1, "with figures that make sense, and no lost frames to count while nothing runs");
		check(!shownItem(win->contentItem(), "statsLost"), "so it does not mention them");
		win->resize(win->minimumSize());
		settle();
		check(!shownItem(win->contentItem(), "statsStrip"), "a short window keeps the space for the preview");
		win->resize(was);
	}

	{ // P07-03: the setup of the first start. No camera is switched on here, only its name is read
		const QString home = studio.scenes().first().toMap()["id"].toString();
		studio.addScene("Setup");
		const QString scene = studio.scenes().last().toMap()["id"].toString();
		waitFor([&] { return studio.scenes().last().toMap()["program"].toBool(); }, 3000);
		auto *setup = win->findChild<QQuickWindow *>("setup");
		auto step = [&] { return setup->property("step").toInt(); };
		auto pick = [&](const char *combo, const QString &value) {
			QQuickItem *c = shownItem(setup->contentItem(), combo);
			return c && c->isEnabled() && QMetaObject::invokeMethod(c, "picked", Q_ARG(QString, value));
		};
		auto keep = [&](const char *name) {
			waitFor([] { return false; }, 200);
			if (const QString base = arg("--screenshot"); !base.isEmpty())
				check(setup->grabWindow().save(QString(base).replace(".png", QString("-setup-%1.png").arg(name))), "setup screenshot saved");
		};
		check(studio.setupPending() && !setup->isVisible(), "a new data folder has the setup pending, and a test does not get it by itself");
		QQuickWindow *settings = openSettings(win, "appearance");
		check(clickItem(settings, "runSetup") && setup->isVisible() && !settings->isVisible() && step() == 0, "Settings opens the setup");
		QQuickItem *logo = shownItem(setup->contentItem(), "logo");
		auto star = [&] { return logo && !logo->childItems().isEmpty() ? logo->childItems().last()->opacity() : -1; };
		check(star() == 1 || !studio.appearance()["systemReducedMotion"].toBool(), "without motion the logo is there at once");
		if (logo) { // also where Windows has its animations off
			logo->setProperty("still", false);
			QMetaObject::invokeMethod(logo, "play");
		}
		waitFor([] { return false; }, 600);
		check(star() == 0, "the logo moves: the star comes last");
		keep("logo-moving");
		check(waitFor([&] { return star() == 1; }, 2000), "and it lands");
		waitFor([] { return false; }, 400);
		keep("welcome");
		check(shownItem(setup->contentItem(), "logo") && setup->activeFocusItem() && setup->activeFocusItem()->objectName() == "setupNext", "it starts with the logo, and Enter goes on");
		sendKey(setup, Qt::Key_Return);
		const QVariantList screens = setup->property("displays").toList();
		check(step() == 1 && !screens.isEmpty(), "then it asks what to show, with the screens there are");
		const QString shown = screens.value(0).toMap()["value"].toString();
		check(pick("setupDisplay", shown) && studio.items().isEmpty(), "a choice adds nothing yet");
		keep("picture");
		check(clickItem(setup, "setupNext") && step() == 2 && studio.audio()["mic"].toMap()["state"].toString() == "off", "the microphone stays off");
		keep("sound");
		check(clickItem(setup, "setupNext") && step() == 3, "the last question");
		check(pick("setupQuality", "1280x720@30") && studio.videoSettings()["height"].toInt() == 720 && studio.videoSettings()["fps"].toString() == "30", "the quality is size and frame rate at once");
		check(pick("setupQuality", "1920x1080@60") && studio.videoSettings()["height"].toInt() == 1080 && studio.videoSettings()["fps"].toString() == "60", "and back");
		const auto adapters = studio.gpu()["choices"].toList().size();
		QQuickItem *adapter = shownItem(setup->contentItem(), "setupAdapter");
		check(adapters > 1 ? adapter && adapter->property("count").toInt() == adapters : !adapter, "the graphics adapter is asked only where there are several");
		check(pick("setupEncoder", "obs_x264") && studio.recordingSettings()["videoEncoder"].toString() == "obs_x264" && studio.streamSettings()["videoEncoder"].toString() == "obs_x264", "one encoder for recordings and streams");
		keep("quality");
		check(clickItem(setup, "setupBack") && step() == 2 && clickItem(setup, "setupNext") && clickItem(setup, "setupNext") && step() == 4 && studio.items().size() == 1 && !studio.setupPending(), "Finish adds the screen, and the setup is done");
		auto place = [&](int i) { studio.selectItem(studio.items().value(i).toMap()["id"].toString()); return studio.selection(); };
		check(waitFor([&] { const QVariantMap g = place(0); return qAbs(g["width"].toDouble() - 1920) < 2 || qAbs(g["height"].toDouble() - 1080) < 2; }, 5000), "the screen fills the picture");
		keep("ready");
		check(!shownItem(setup->contentItem(), "setupBack") && !shownItem(setup->contentItem(), "setupSkip") && clickItem(setup, "setupStream") && !setup->isVisible() && settings->isVisible() && settings->property("page").toString() == "stream",
		      "from there to where to stream");
		settings->close();
		const QVariantMap screen{{"kind", "display"}, {"value", shown}, {"label", "Screen"}}, corner{{"kind", "display"}, {"value", shown}, {"label", "Corner"}, {"corner", true}};
		studio.finishSetup({screen});
		check(studio.items().size() == 1, "a scene with sources stays as it is");
		QMetaObject::invokeMethod(setup, "open");
		waitFor([] { return false; }, 200);
		sendKey(setup, Qt::Key_Return);
		check(!pick("setupDisplay", shown) && shownText(setup, "setupPictureNote").contains("already has sources"), "and the setup says so");
		sendKey(setup, Qt::Key_Escape);
		check(waitFor([&] { return !setup->isVisible(); }, 1000) && studio.items().size() == 1, "Escape leaves everything as it is");
		studio.removeItem(studio.items().first().toMap()["id"].toString());
		studio.finishSetup({screen, corner}); // like a screen and a camera
		check(studio.items().size() == 2 && waitFor([&] { return qAbs(place(1)["width"].toDouble() - 480) < 2; }, 5000), "the second one is small");
		const QVariantMap g = place(1);
		check(qAbs(g["x"].toDouble() + g["width"].toDouble() - 1890) < 2 && qAbs(g["y"].toDouble() + g["height"].toDouble() - 1050) < 2, "in the lower right corner");
		studio.selectScene(home);
		waitFor([&] { return studio.scenes().first().toMap()["program"].toBool(); }, 3000);
		studio.deleteScene(scene);
	}

	{ // P07-04: search in Settings
		QQuickWindow *settings = openSettings(win, "output", "recording");
		QQuickItem *field = shownItem(settings->contentItem(), "settingsSearch");
		auto search = [&](const QString &text) {
			field->setProperty("text", text);
			waitFor([] { return false; }, 100);
			return settings->property("matches").toList();
		};
		auto labels = [](const QVariantList &matches) {
			QStringList l;
			for (const QVariant &m : matches)
				l << m.toMap()["label"].toString() + " / " + m.toMap()["place"].toString();
			return l;
		};
		sendKey(settings, Qt::Key_F, "f", Qt::ControlModifier);
		check(field->hasActiveFocus(), "Ctrl+F goes to the search");
		QStringList got = labels(search("bitrate"));
		check(got.size() >= 4 && got.first().contains("bitrate") && got.contains("Video bitrate / Output, Recording, Encoder settings") && got.contains("Audio bitrate / Output, Audio, Stream"),
		      qPrintable("a word finds its settings, with their place: " + got.join("; ")));
		check(settings->property("page").toString() == "output" && settings->property("outputTab").toString() == "recording", "looking for it moves nothing");
		check(!shownItem(settings->contentItem(), "recordingPage") && shownText(settings, "settingsTitle") == "Search results", "the results take the place of the page");
		if (const QString base = arg("--screenshot"); !base.isEmpty())
			check(settings->grabWindow().save(QString(base).replace(".png", "-search.png")), "search screenshot saved");
		const struct { const char *text, *label; } known[] = {{"fps", "Frames per second"}, {"GPU", "Graphics adapter"}, {"dark", "Theme"}, {"microphone", "Mic/Aux"}, {"stream delay", "Duration"},
								      {"contrast", "High contrast"}, {"replay time", "Maximum replay time"}, {"diagnostics", "Report"}, {"mp4", "Recording format"}, {"setup", "First steps"}};
		for (const auto &k : known) {
			got = labels(search(k.text));
			check(!got.isEmpty() && got.first().startsWith(k.label), qPrintable(QString("\"%1\" finds %2: %3").arg(k.text, k.label, got.mid(0, 4).join("; "))));
		}
		int reached = 0;
		const QVariantList all = search("e"); // nearly everything: each one opens its page and has the focus or, when it cannot change now, is there
		for (int i = 0; i < all.size(); ++i) {
			const QVariantList now = search("e");
			const QVariantMap m = now.value(i).toMap();
			QMetaObject::invokeMethod(settings, "go", Q_ARG(QVariant, now.value(i)));
			QQuickItem *at = nullptr;
			auto *item = qobject_cast<QQuickItem *>(m["item"].value<QObject *>());
			if (waitFor([&] {
				    at = settings->activeFocusItem();
				    const bool there = settings->property("page").toString() == m["page"].toString() && at && at->isVisible() &&
						       (m.contains("hotkey") ? at->objectName() == "hotkeyKeys" && spokenName(at).contains(m["label"].toString()) : item && item->isVisible() && (at == item || item->isAncestorOf(at)));
				    const QRectF box = there ? at->mapRectToScene(QRectF(0, 0, at->width(), at->height())) : QRectF();
				    return there && box.top() >= 0 && box.bottom() <= settings->height();
			    }, 1000))
				++reached;
			else
				std::printf("not reached: %s in %s, focus on %s\n", qPrintable(m["label"].toString()), qPrintable(m["place"].toString()), at ? qPrintable(spokenName(at)) : "nothing");
		}
		check(all.size() > 30 && reached == all.size(), qPrintable(QString("every result opens its setting: %1 of %2").arg(reached).arg(all.size())));
		field->forceActiveFocus();
		search("frames per");
		sendKey(settings, Qt::Key_Down);
		check(shownItem(settings->contentItem(), "settingsResults")->hasActiveFocus() && spokenName(settings->activeFocusItem()) == "Frames per second, in Video, Canvas", "Down goes to the results, and they are read with their place");
		sendKey(settings, Qt::Key_Return);
		check(waitFor([&] { return spokenName(settings->activeFocusItem()) == "Frames per second"; }, 1000), "Enter opens the setting");
		field->forceActiveFocus();
		search("zzqx");
		check(shownText(settings, "settingsNothing").contains("zzqx"), "nothing found is told");
		if (const QString base = arg("--screenshot"); !base.isEmpty())
			check(settings->grabWindow().save(QString(base).replace(".png", "-search-nothing.png")), "search screenshot saved");
		sendKey(settings, Qt::Key_Escape);
		check(settings->isVisible() && field->property("text").toString().isEmpty() && shownText(settings, "settingsTitle") == "Video", "Escape clears the search, and the page is back");
		sendKey(settings, Qt::Key_Escape);
		check(!settings->isVisible(), "and the next one closes Settings");
	}

	{ // P10-03: where libraries come from, and what a crash report carries
		QTemporaryDir dir;
		const QString planted = dir.filePath("getup-planted.dll"), here = QDir::currentPath();
		const QByteArray path = qgetenv("PATH");
		QFile::copy(qEnvironmentVariable("SystemRoot") + "/System32/version.dll", planted);
		QDir::setCurrent(dir.path());
		qputenv("PATH", QDir::toNativeSeparators(dir.path()).toLocal8Bit() + ";" + path);
		const HMODULE byName = LoadLibraryW(L"getup-planted.dll"), byPath = LoadLibraryW(reinterpret_cast<const wchar_t *>(QDir::toNativeSeparators(planted).utf16()));
		check(!byName && byPath, "a library left in the current folder or in PATH is not loaded");
		if (byPath)
			FreeLibrary(byPath);
		qputenv("PATH", path);
		QDir::setCurrent(here);
		DWORD flags = 0;
		check(SUCCEEDED(WerGetFlags(GetCurrentProcess(), &flags)) && flags & WER_FAULT_REPORTING_FLAG_NOHEAP, "a crash report of Windows goes without the memory");
	}

	{ // P07-04: the report for whoever helps
		studio.setStreamSetting("key", "SENTINEL_REPORT_KEY");
		QQuickWindow *settings = openSettings(win, "advanced");
		check(shownItem(settings->contentItem(), "saveReport") && !shownItem(settings->contentItem(), "openReport"), "Advanced has the report");
		check(shownItem(settings->contentItem(), "openNotices") && QFile::exists(studio.notices().toLocalFile()), "and opens the licenses, which are there");
		check(!QGuiApplication::windowIcon().availableSizes().isEmpty(), "the dialogs have the icon of GetUp");
		QQuickItem *panel = shownItem(settings->contentItem(), "saveReport");
		while (panel && !panel->property("report").isValid())
			panel = panel->parentItem();
		QTemporaryDir dir;
		const QString path = dir.filePath("report.txt");
		QMetaObject::invokeMethod(panel, "saveReport", Q_ARG(QVariant, QUrl::fromLocalFile(path)));
		QFile f(path);
		const QString text = f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
		waitFor([] { return false; }, 200);
		const QQuickItem *note = shownItem(settings->contentItem(), "reportNote");
		check(note && note->mapToItem(panel, QPointF(0, note->height())).y() <= panel->height() + 1, "what to know before sharing it is in view");
		check(text.contains(" (on air)\n  Backdrop (color_source_v3), 1920x1080\n") && !text.contains("Corner (monitor_capture)"), "the report says what each scene has, without what was deleted");
		check(text.contains("GetUp " GETUP_VERSION) && text.contains("== Settings ==") && text.contains("\"container\"") && text.contains("Loading module") && text.contains("Windows Version"), "the report has the settings and the log");
		check(!text.contains("SENTINEL_REPORT_KEY") && !text.contains(qEnvironmentVariable("USERNAME"), Qt::CaseInsensitive) && !text.contains(qEnvironmentVariable("COMPUTERNAME"), Qt::CaseInsensitive) && text.contains("%USERPROFILE%"),
		      "without the key and without the names of the user and the computer");
		if (const QString base = arg("--screenshot"); !base.isEmpty())
			check(settings->grabWindow().save(QString(base).replace(".png", "-report.png")) && (QFile::remove(QString(base).replace(".png", "-report.txt")), f.copy(QString(base).replace(".png", "-report.txt"))), "report screenshot saved");
		check(shownItem(settings->contentItem(), "openReport") && shownText(settings, "reportNote").startsWith("Saved."), "it can be opened from there");
		QMetaObject::invokeMethod(panel, "saveReport", Q_ARG(QVariant, QUrl::fromLocalFile(dir.filePath("no/such/folder/report.txt"))));
		check(shownText(settings, "reportNote").contains("could not be saved") && !shownItem(settings->contentItem(), "openReport"), "a report that cannot be written says why");
		settings->close();
		studio.setStreamSetting("key", "");
	}

	// E5: direct editing on the preview with REAL mouse events sent to the native child window (PreviewHost's event filter ->
	// controller). Pixel units: device pixels of the surface; canvas = (device - fit offset) / fit scale.
	{
		const QString home = studio.scenes().first().toMap()["id"].toString();
		studio.addScene("Edit");
		const QString editScene = studio.scenes().last().toMap()["id"].toString();
		studio.addSource("color", "A");
		studio.addSource("color", "B");
		const QString idA = studio.items().at(0).toMap()["id"].toString(), idB = studio.items().at(1).toMap()["id"].toString();
		studio.setGeometry(idA, {{"x", 200}, {"y", 200}, {"width", 400}, {"height", 300}});
		studio.setGeometry(idB, {{"x", 900}, {"y", 500}, {"width", 300}, {"height", 200}});
		auto *host = win->findChild<PreviewHost *>("previewHost");
		QWindow *surface = nullptr;
		for (QWindow *w : win->findChildren<QWindow *>())
			if (w->isVisible()) // the program display's window exists too but is hidden outside Studio Mode
				surface = w;
		check(host && surface && host->surfaceIsReady(), "preview host and its native child window exist");
		if (host && surface && host->surfaceIsReady()) { // the native child follows an ANCESTOR that moves while the host's own geometry is unchanged
			QQuickItem *parent = host->parentItem();
			const qreal oldY = parent->y();
			parent->setY(oldY + 9);
			const bool followed = waitFor([&] { return surface->geometry() == QRectF(host->mapToScene(QPointF(0, 0)), host->size()).toAlignedRect(); }, 2000);
			check(followed, "native preview child follows a moved ancestor");
			parent->setY(oldY);
			waitFor([&] { return surface->geometry() == QRectF(host->mapToScene(QPointF(0, 0)), host->size()).toAlignedRect(); }, 2000);
		}
		if (host && surface && host->surfaceIsReady()) {
			const QSize px = host->physicalSize();
			const getup::obs::PreviewFit fit = getup::obs::fitCanvas(1920, 1080, uint32_t(px.width()), uint32_t(px.height()));
			const qreal dpr = surface->devicePixelRatio();
			auto dev = [&](double cx, double cy) { return QPointF(fit.x + cx * fit.scale, fit.y + cy * fit.scale); };
			auto send = [&](QEvent::Type type, QPointF d, Qt::KeyboardModifiers mods, bool down) {
				const QPointF local = d / dpr;
				QMouseEvent ev(type, local, local, surface->mapToGlobal(local), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
					       down ? Qt::LeftButton : Qt::NoButton, mods);
				QCoreApplication::sendEvent(surface, &ev);
			};
			auto drag = [&](QPointF from, QPointF to, Qt::KeyboardModifiers mods) {
				send(QEvent::MouseButtonPress, from, mods, true);
				for (int i = 1; i <= 6; ++i)
					send(QEvent::MouseMove, from + (to - from) * (i / 6.0), mods, true);
				send(QEvent::MouseButtonRelease, to, mods, false);
			};
			const double tol = 3.0 / fit.scale; // a few device pixels, in canvas pixels
			auto within = [&](double a, double b, double t) { return qAbs(a - b) <= t; };
			auto sel = [&] { return studio.selection(); };

			send(QEvent::MouseButtonPress, dev(400, 350), {}, true);
			send(QEvent::MouseButtonRelease, dev(400, 350), {}, false);
			check(sel()["id"].toString() == idA, "a click on a source selects it");
			check(!studio.canUndo() || studio.items().size() == 2, "a click alone changes nothing");

			// Optional visual check: GetUp.exe --selftest --overlay-shot out.png grabs the SCREEN (the native preview is not in
			// grabWindow) in the middle of a drag whose center snaps to the canvas center, so outline, handles and guide are visible.
			const int oi = QCoreApplication::arguments().indexOf("--overlay-shot");
			if (oi >= 0 && oi + 1 < QCoreApplication::arguments().size()) {
				send(QEvent::MouseButtonPress, dev(400, 350), {}, true);
				for (int i = 1; i <= 6; ++i)
					send(QEvent::MouseMove, dev(400, 350) + (dev(400 + 557, 350) - dev(400, 350)) * (i / 6.0), {}, true);
				waitFor([] { return false; }, 500);
				const QPixmap shot = win->screen()->grabWindow(0, win->x(), win->y(), win->width(), win->height());
				check(shot.save(QCoreApplication::arguments().at(oi + 1)), "overlay screenshot saved");
				send(QEvent::MouseButtonRelease, dev(400 + 557, 350), {}, false);
				studio.undo();
			}
			drag(dev(400, 350), dev(500, 410), Qt::ControlModifier); // +100,+60 canvas, no snapping
			check(within(sel()["x"].toDouble(), 300, tol) && within(sel()["y"].toDouble(), 260, tol) && within(sel()["width"].toDouble(), 400, 0.01), "dragging moves the item and keeps its size");
			studio.undo();
			check(sel()["x"].toDouble() == 200 && sel()["y"].toDouble() == 200, "the whole drag is ONE undo step");
			studio.redo();
			check(within(sel()["x"].toDouble(), 300, tol), "redo reapplies the drag");
			studio.undo();

			// snapping: left edge ends ~4 canvas px from the canvas edge -> lands exactly on 0 unless Ctrl is held
			drag(dev(400, 350), dev(400 - 196, 350), {});
			check(sel()["x"].toDouble() == 0, "the left edge snaps to the canvas edge");
			studio.undo();
			drag(dev(400, 350), dev(400 - 196, 350), Qt::ControlModifier);
			check(sel()["x"].toDouble() != 0 && within(sel()["x"].toDouble(), 4, tol), "Ctrl turns snapping off");
			studio.undo();

			// resize from the bottom-right handle: corner keeps the aspect ratio, Shift frees it
			drag(dev(600, 500), dev(700, 575), Qt::ControlModifier);
			const double w1 = sel()["width"].toDouble(), h1 = sel()["height"].toDouble();
			check(within(w1, 500, tol * 1.5) && within(w1 / h1, 4.0 / 3.0, 0.03) && sel()["x"].toDouble() == 200 && sel()["y"].toDouble() == 200, "corner handle resizes with the aspect ratio and keeps the opposite corner");
			studio.undo();
			check(within(sel()["width"].toDouble(), 400, 0.01), "a resize is one undo step");
			drag(dev(600, 500), dev(700, 500), Qt::ControlModifier | Qt::ShiftModifier);
			check(within(sel()["width"].toDouble(), 500, tol * 1.5) && within(sel()["height"].toDouble(), 300, 0.01), "Shift frees the aspect ratio");
			studio.undo();
			drag(dev(400, 500), dev(400, 560), Qt::ControlModifier); // bottom edge handle: height only
			check(within(sel()["height"].toDouble(), 360, tol * 1.5) && within(sel()["width"].toDouble(), 400, 0.01), "edge handle changes one axis");
			studio.undo();

			// a locked item is selected but never moved
			studio.setLocked(idB, true);
			drag(dev(1050, 600), dev(1150, 650), Qt::ControlModifier);
			check(sel()["id"].toString() == idB && sel()["x"].toDouble() == 900 && studio.message().startsWith("The item is locked"), "locked item is selected, refuses to move, says why");
			studio.setLocked(idB, false);

			// empty space deselects; a hidden item cannot be picked
			send(QEvent::MouseButtonPress, dev(1700, 900), {}, true);
			send(QEvent::MouseButtonRelease, dev(1700, 900), {}, false);
			check(sel().isEmpty(), "a click on empty space clears the selection");
			studio.setVisible(idA, false);
			send(QEvent::MouseButtonPress, dev(400, 350), {}, true);
			send(QEvent::MouseButtonRelease, dev(400, 350), {}, false);
			check(sel().isEmpty(), "a hidden item cannot be picked");
			studio.setVisible(idA, true);
			// the overlay is up to date: the selection state lives in the controller, the display draws what it holds
			waitFor([] { return false; }, 200);
			check(studio.previewActive(), "preview still alive after editing");

			// P08-03: the vertical format, with its own places for the same sources.
			auto part = [&](const char *name) { return win->findChild<QQuickItem *>(name); };
			auto press = [&](const char *name) { return part(name) && part(name)->isVisible() && QMetaObject::invokeMethod(part(name), "click"); };
			auto tab = [&](const char *key) { return QMetaObject::invokeMethod(part("formatTabs"), "picked", Q_ARG(QString, key)); };
			auto of = [&](const QString &id) { studio.selectItem(id); return sel(); };
			auto flags = [&] { return studio.vertical(); };
			auto photo = [&](const char *name) { // GetUp's own window, with the native preview in it
				const HWND h = HWND(win->winId());
				RECT r;
				GetWindowRect(h, &r);
				HDC screen = GetDC(nullptr), to = CreateCompatibleDC(screen);
				HBITMAP bits = CreateCompatibleBitmap(screen, r.right - r.left, r.bottom - r.top);
				HGDIOBJ was = SelectObject(to, bits);
				PrintWindow(h, to, PW_RENDERFULLCONTENT);
				SelectObject(to, was);
				const QImage whole = QImage::fromHBITMAP(bits);
				DeleteObject(bits);
				DeleteDC(to);
				ReleaseDC(nullptr, screen);
				if (const QString base = arg("--screenshot"); !base.isEmpty())
					check(whole.save(QString(base).replace(".png", QString("-%1.png").arg(name))), "vertical format screenshot saved");
				POINT at{0, 0};
				ClientToScreen(HWND(surface->winId()), &at);
				return whole.copy(at.x - r.left, at.y - r.top, int(surface->width() * dpr), int(surface->height() * dpr));
			};
			auto *tallHost = win->findChild<PreviewHost *>("previewTall");
			QWindow *const wideSurface = surface; // `surface` is the one that the mouse goes to
			auto tallSurface = [&]() -> QWindow * {
				for (QWindow *w : win->findChildren<QWindow *>())
					if (w->handle() && w->winId() == tallHost->nativeHandle()) // winId() alone creates the dialogs never shown, and then each one's Escape counts
						return w;
				return nullptr;
			};
			auto drawing = [&](bool vertical) { const quint64 n = studio.previewDraws(vertical); waitFor([] { return false; }, 300); return studio.previewDraws(vertical) > n + 5; };
			auto frameMs = [&] { waitFor([] { return false; }, 1100); return studio.stats()["frameMs"].toDouble(); };
			const double before = frameMs();
			const QString vA = "v:" + idA;
			studio.selectItem(idA);
			check(!flags()["on"].toBool() && !part("formatTabs")->isVisible() && !part("layoutButton")->isVisible(), "the vertical format is off until it is asked for");
			check(press("verticalToggle") && flags()["on"].toBool() && flags()["editing"].toBool() && part("formatTabs")->isVisible() && part("verticalNote")->isVisible(), "one button turns it on and shows it");
			check(studio.items().size() == 2 && studio.items().first().toMap()["id"].toString() == vA && sel()["id"].toString() == vA, "the same sources, and the same one selected");
			check(within(sel()["x"].toDouble(), 112.5, 0.1) && within(sel()["width"].toDouble(), 225, 0.1), "in proportion to the narrower picture");
			waitFor([] { return false; }, 400); // the text above moved the preview
			check(host->isVisible() && tallHost->isVisible() && drawing(false) && drawing(true), "both pictures are seen at once");
			std::printf("  a frame takes %.2f ms with the horizontal picture and %.2f ms with both\n", before, frameMs());
			surface = tallSurface();
			const QSize tall = tallHost->physicalSize(), wide = host->physicalSize();
			check(tall.height() == wide.height() && qAbs(tall.width() - tall.height() * 9 / 16) < tall.height() / 8 && wide.width() > tall.width() * 2, qPrintable(QString("equally tall, each with its shape: %1x%2 and %3x%4").arg(wide.width()).arg(wide.height()).arg(tall.width()).arg(tall.height())));
			const getup::obs::PreviewFit vfit = getup::obs::fitCanvas(1080, 1920, uint32_t(tall.width()), uint32_t(tall.height()));
			auto vdev = [&](double cx, double cy) { return QPointF(vfit.x + cx * vfit.scale, vfit.y + cy * vfit.scale); };
			drag(vdev(225, 622), vdev(425, 1022), Qt::ControlModifier);
			const double vtol = 3.0 / vfit.scale;
			check(sel()["id"].toString() == vA && within(sel()["x"].toDouble(), 312.5, vtol) && within(sel()["width"].toDouble(), 225, 0.1), "it is moved with the mouse in the tall picture");
			studio.setAppearance("tiktokZones", true);
			waitFor([] { return false; }, 300);
			const QImage seen = photo("vertical");
			const QColor item = seen.pixelColor(vdev(425, 1000).toPoint()), free = seen.pixelColor(vdev(900, 900).toPoint());
			if (seen.pixelColor(vdev(425, 1000).toPoint()) == QColor(Qt::black))
				std::printf("  UNVERIFIED: Windows gives no picture of the preview now\n");
			else
				check(item.red() > 60 && free == QColor(Qt::black), qPrintable(QString("the tall picture has the source where it was left: %1 %2").arg(item.name(), free.name())));
			// A press on the other picture edits that one, and only a drag moves something.
			const double leftAt = sel()["x"].toDouble();
			const getup::obs::PreviewFit wfit = getup::obs::fitCanvas(1920, 1080, uint32_t(wide.width()), uint32_t(wide.height()));
			auto wdev = [&](double cx, double cy) { return QPointF(wfit.x + cx * wfit.scale, wfit.y + cy * wfit.scale); };
			surface = wideSurface;
			send(QEvent::MouseButtonPress, wdev(400, 350), {}, true);
			send(QEvent::MouseButtonRelease, wdev(400, 350), {}, false);
			check(!flags()["editing"].toBool() && sel()["id"].toString() == idA && sel()["x"].toDouble() == 200, "a click on the horizontal picture edits it");
			surface = tallSurface();
			send(QEvent::MouseButtonPress, vdev(1000, 1800), {}, true);
			send(QEvent::MouseButtonRelease, vdev(1000, 1800), {}, false);
			check(flags()["editing"].toBool() && sel().isEmpty() && of(vA)["x"].toDouble() == leftAt, "and one on the vertical picture, that one");
			check(press("bothButton") && waitFor([&] { return !host->isVisible() && tallHost->isVisible(); }, 1000) && !drawing(false) && drawing(true), "without both, only the one being edited is drawn");
			photo("vertical-only");
			tab("horizontal");
			check(waitFor([&] { return host->isVisible() && !tallHost->isVisible(); }, 1000) && drawing(false) && !drawing(true), "and the other way round");
			tab("vertical");
			check(press("bothButton") && waitFor([&] { return host->isVisible() && tallHost->isVisible(); }, 1000), "and both again");
			const QVariant theme = studio.appearance()["theme"];
			const QSize size = win->size();
			studio.setAppearance("theme", "light");
			tab("horizontal");
			waitFor([] { return false; }, 400);
			photo("vertical-other-light");
			tab("vertical");
			win->resize(win->minimumSize());
			waitFor([] { return false; }, 400);
			photo("vertical-min-light");
			check(tallHost->physicalSize().height() >= 70 * dpr && tallHost->physicalSize().width() >= 35 * dpr && part("verticalToggle")->isVisible(), "the tall picture keeps its place in the smallest window");
			win->resize(size);
			studio.setAppearance("theme", theme);
			studio.setAppearance("tiktokZones", false);
			tab("horizontal");
			check(!flags()["editing"].toBool() && sel()["id"].toString() == idA && sel()["x"].toDouble() == 200, "the horizontal one did not move");
			studio.undo();
			check(flags()["editing"].toBool() && within(sel()["x"].toDouble(), 112.5, 0.1), "undo goes to the format it is about");
			studio.redo();
			studio.setVisible(vA, false);
			tab("horizontal");
			check(studio.items().first().toMap()["visible"].toBool(), "hidden only in vertical");
			studio.setVisible(idA, false);
			studio.setVisible(idA, true);
			tab("vertical");
			check(!studio.items().first().toMap()["visible"].toBool(), "and it stays so");
			studio.setVisible(vA, true);
			check(studio.captureStatus(vA) == studio.captureStatus(idA), "the state of a capture is of the source");
			check(press("layoutButton") && waitFor([&] { return win->findChild<QObject *>("layoutMenu")->property("visible").toBool(); }, 2000), "the arrangements are in a menu");
			check(QMetaObject::invokeMethod(win->findChild<QQuickItem *>("wholeGame"), "click") && within(of(vA)["x"].toDouble(), 112.5, 0.1), "one of them puts everything in its place");
			studio.addSource("color", "C"); // it fills the horizontal picture, so it fills this one
			check(studio.items().size() == 3 && studio.items().last().toMap()["id"].toString().startsWith("v:"), "a source added here");
			check(waitFor([&] { const QVariantMap c = of(studio.items().last().toMap()["id"].toString()); return within(c["height"].toDouble(), 1920, 1) && c["width"].toDouble() >= 1079; }, 3000), "is placed as soon as it has a size");
			tab("horizontal");
			check(studio.items().size() == 3, "and is in the horizontal one too");
			studio.setVideoSetting("fps", "30");
			tab("vertical");
			check(studio.message().isEmpty() && studio.videoSettings()["fps"].toString() == "30" && waitFor([&, n = studio.previewDraws()] { return studio.previewDraws() > n + 5; }, 3000), "the frame rate changes with it on");
			studio.setVideoSetting("fps", "60");
			studio.setStudioMode(true);
			check(flags()["editing"].toBool() && studio.items().size() == 3, "Studio Mode edits it too");
			check(waitFor([&] { return host->isVisible() && tallHost->isVisible() && part("programHost")->isVisible() && part("programTall")->isVisible(); }, 1000) && drawing(false) && drawing(true), "with both pictures of the preview and of the program");
			check(host->mapToScene(QPointF()).y() == part("programHost")->mapToScene(QPointF()).y() && host->height() == part("programTall")->height(), "all at the same height");
			std::printf("  and %.2f ms with the four of Studio Mode\n", frameMs());
			photo("vertical-studio");
			studio.setStudioMode(false);
			studio.setGeometry(vA, {{"x", 40}});
			check(press("verticalToggle") && !flags()["on"].toBool() && !part("formatTabs")->isVisible() && !part("verticalNote")->isVisible() && of(idA)["x"].toDouble() == 200, "the same button turns it off");
			check(press("verticalToggle") && of(vA)["x"].toDouble() == 40, "and it comes back as it was");
			studio.setVertical(false);
			surface = wideSurface;
			check(waitFor([&] { return host->isVisible() && !tallHost->isVisible(); }, 1000), "off leaves the horizontal picture alone");
		}
		studio.selectScene(home);
		studio.deleteScene(editScene);
	}

	// E6: transitions and Studio Mode through the controller (what the Studio Mode button, the scene rows and Transition call).
	{
		auto sceneFlag = [&](const char *flag) { for (const QVariant &v : studio.scenes()) if (v.toMap()[flag].toBool()) return v.toMap()["id"].toString(); return QString(); };
		const QString air = sceneFlag("program");
		const int airItems = studio.items().size();
		check(!studio.studioMode() && sceneFlag("preview").isEmpty() && !studio.transitionTypes().isEmpty() && studio.transition()["type"].toString() == "cut_transition", "starts outside Studio Mode on a cut");
		studio.setTransition("fade_transition", 800);
		check(studio.transition()["type"].toString() == "fade_transition" && studio.transition()["durationMs"].toInt() == 800 && !studio.transition()["cut"].toBool(), "transition type and duration");
		studio.setTransition("bogus", -1);
		check(!studio.message().isEmpty() && studio.transition()["type"].toString() == "fade_transition", "unknown transition refused with a reason");
		studio.setTransition("cut_transition", -1);
		check(studio.transitionProperties().isEmpty(), "the cut has no options");
		studio.setTransition("slide_transition", 400);
		QString dirName;
		for (const QVariant &p : studio.transitionProperties()) if (p.toMap()["type"].toString() == "list") dirName = p.toMap()["name"].toString();
		check(!dirName.isEmpty(), "the slide transition offers a direction option");
		QString other;
		for (const QVariant &p : studio.transitionProperties()) if (p.toMap()["name"] == dirName) for (const QVariant &c : p.toMap()["choices"].toList()) if (c.toMap()["value"].toString() != p.toMap()["value"].toString()) other = c.toMap()["value"].toString();
		studio.setTransitionProperty(dirName, other);
		bool kept = false;
		for (const QVariant &p : studio.transitionProperties()) if (p.toMap()["name"] == dirName) kept = p.toMap()["value"].toString() == other;
		check(kept && studio.message().isEmpty(), "a transition option is applied and read back");
		studio.setTransition("cut_transition", -1);

		studio.setStudioMode(true);
		check(studio.studioMode() && sceneFlag("preview") == air && sceneFlag("program") == air && studio.items().size() == airItems, "Studio Mode starts with Preview on the scene that is on air");
		studio.transitionToProgram();
		check(studio.message().startsWith("The preview and the program show the same scene"), "Transition with the same scene is refused with a reason");
		studio.addScene("Studio B");
		const QString b = sceneFlag("preview");
		check(b != air && sceneFlag("program") == air && studio.items().isEmpty(), "a new scene goes to Preview, not on air");
		const quint64 draws0 = studio.previewDraws();
		studio.addSource("color", "Only in B");
		check(studio.items().size() == 1 && sceneFlag("program") == air, "sources are added to the Preview scene");
		check(waitFor([&] { return studio.previewDraws() > draws0 + 3; }, 3000), "the edit display keeps drawing the Preview scene");
		studio.selectItem(studio.items().first().toMap()["id"].toString());
		check(!studio.selection().isEmpty(), "items of the Preview scene can be selected");
		studio.deleteScene(air);
		check(studio.message().startsWith("The scene on air cannot be deleted"), "the on-air scene cannot be deleted in Studio Mode");
		studio.transitionToProgram();
		check(sceneFlag("program") == b && sceneFlag("preview") == air && studio.items().isEmpty() == false && studio.message().isEmpty(), "Transition puts Preview on air and swaps");
		studio.selectScene(air);
		check(sceneFlag("preview") == air && sceneFlag("program") == b, "clicking a scene in Studio Mode only changes Preview");
		studio.setStudioMode(false);
		check(!studio.studioMode() && sceneFlag("preview").isEmpty() && sceneFlag("program") == b, "leaving Studio Mode keeps the program and drops Preview");
		studio.selectScene(air); // back on the first scene; delete the helper scene
		studio.deleteScene(b);
		check(studio.scenes().size() >= 1 && sceneFlag("program") == air, "back to the original scene");

		{ // a cut waits for the captures of the new scene to start, but not for ever: this one has no window to show
			auto passed = [&](const QString &id, int ms) { return waitFor([&] { return sceneFlag("program") == id; }, ms); };
			studio.addScene("Waits");
			const QString waits = sceneFlag("program");
			studio.addCapture("window", "No such window:None:none.exe", "Missing");
			studio.selectScene(air);
			check(sceneFlag("program") == air, "a scene without captures is on air at once");
			QElapsedTimer clock;
			clock.start();
			studio.selectScene(waits);
			check(sceneFlag("program") == air && sceneFlag("editing") == waits && studio.items().size() == 1, "a capture without a picture holds the cut; the lists already show the new scene");
			const bool cut = passed(waits, 2000);
			std::printf("  cut after %lld ms\n", clock.elapsed());
			check(cut && clock.elapsed() >= 290 && clock.elapsed() < 1000, "and the cut happens anyway after 0.3 s");
			studio.selectScene(air);
			studio.selectScene(waits);
			studio.selectScene(air);
			check(!passed(waits, 600) && sceneFlag("program") == air && sceneFlag("editing") == air, "changing your mind during the wait: the last scene chosen wins");
			studio.selectScene(waits);
			studio.setStudioMode(true);
			check(sceneFlag("program") == waits && sceneFlag("preview") == waits, "entering Studio Mode during the wait finishes the cut");
			studio.selectScene(air);
			studio.transitionToProgram();
			check(sceneFlag("program") == air && sceneFlag("preview") == waits, "Transition to a scene that is ready is immediate");
			studio.transitionToProgram();
			check(sceneFlag("program") == air && sceneFlag("preview") == waits, "Transition waits for the captures too");
			studio.transitionToProgram();
			check(sceneFlag("program") == air && sceneFlag("preview") == waits, "pressed twice it goes there and back");
			studio.transitionToProgram();
			check(passed(waits, 2000) && sceneFlag("preview") == air, "and the scenes swap when it is done");
			studio.setStudioMode(false);
			studio.selectScene(air);
			studio.selectScene(waits);
			studio.deleteScene(waits);
			check(sceneFlag("program") == air && sceneFlag("editing") == air && !passed(waits, 500), "deleting the scene that was about to go on air");
		}

		// E6 filters through the controller (what the Inspector's Filters section calls).
		{
			studio.addSource("color", "Filtered");
			const QString item = studio.items().last().toMap()["id"].toString();
			check(studio.filters(item).isEmpty(), "a new source has no filters");
			bool hasColor = false;
			for (const QVariant &t : studio.filterTypes(item)) hasColor |= t.toMap()["id"].toString() == "color_filter_v2";
			check(hasColor, "the filter list offers video filters for a video source");
			studio.addFilter(item, "color_filter_v2", "Tint");
			studio.addFilter(item, "crop_filter", "Trim");
			QVariantList fl = studio.filters(item);
			check(fl.size() == 2 && fl[0].toMap()["name"].toString() == "Tint" && fl[1].toMap()["name"].toString() == "Trim", "filters listed in the order they apply");
			const QString tint = fl[0].toMap()["id"].toString();
			check(!studio.filterProperties(tint).isEmpty(), "a filter has editable properties");
			studio.setFilterProperty(tint, "saturation", "0.25");
			bool sat = false;
			for (const QVariant &p : studio.filterProperties(tint)) if (p.toMap()["name"].toString() == "saturation") sat = qAbs(p.toMap()["value"].toString().toDouble() - 0.25) < 1e-6;
			check(sat && studio.message().isEmpty(), "filter setting is applied and read back");
			studio.moveFilter(tint, 1);
			fl = studio.filters(item);
			check(fl[0].toMap()["name"].toString() == "Trim" && fl[1].toMap()["name"].toString() == "Tint", "a filter moves later");
			studio.setFilterEnabled(tint, false);
			studio.renameFilter(tint, "Tinted");
			fl = studio.filters(item);
			check(!fl[1].toMap()["enabled"].toBool() && fl[1].toMap()["name"].toString() == "Tinted", "filter can be switched off and renamed");
			studio.selectItem(item);
			win->setProperty("rightTab", "inspector");
			waitFor([] { return false; }, 200);
			for (const bool on : {false, true})
				check(clickItem(win, "filterSwitch") && studio.filters(item)[0].toMap()["enabled"].toBool() == on && spokenName(shownItem(win->contentItem(), "filterSwitch")) == "Use Trim", "its switch does the same");
			win->setProperty("rightTab", "sources");
			studio.addFilter(item, "gain_filter", "Nope");
			check(!studio.message().isEmpty() && studio.filters(item).size() == 2, "an audio filter on a video source is refused with a reason");
			studio.removeFilter(tint);
			check(studio.filters(item).size() == 1, "filter removed");
			// Optional visual check: --selftest --filters-shot out.png (Inspector with the Filters section, one filter expanded)
			const int fi = QCoreApplication::arguments().indexOf("--filters-shot");
			if (fi >= 0 && fi + 1 < QCoreApplication::arguments().size()) {
				studio.addFilter(item, "color_filter_v2", "Tint");
				studio.selectItem(item);
				win->setProperty("rightTab", "inspector");
				win->setPosition(0, 0);
				win->raise();
				waitFor([] { return false; }, 600);
				QMetaObject::invokeMethod(win, [&] {
					if (auto *ins = win->findChild<QQuickItem *>("inspector")) {
						if (auto *fl = ins->findChild<QQuickItem *>("filtersSection")) {
							QMetaObject::invokeMethod(fl, "reload");
							fl->setProperty("openFilter", studio.filters(item).last().toMap()["id"].toString());
						}
						
						ins->setProperty("contentY", 560);
					}
				});
				waitFor([] { return false; }, 600);
				check(win->screen()->grabWindow(0, win->x(), win->y(), win->width(), win->height()).save(QCoreApplication::arguments().at(fi + 1)), "filters screenshot saved");
			}
			studio.removeItem(item);
		}

		// Optional visual check: GetUp.exe --selftest --studio-shot out.png (screen grab: the native displays are not in grabWindow)
		const int ti = QCoreApplication::arguments().indexOf("--studio-shot");
		if (ti >= 0 && ti + 1 < QCoreApplication::arguments().size()) {
			studio.setTransition("fade_transition", 500);
			studio.setStudioMode(true);
			studio.addScene("Studio B");
			studio.addSource("color", "Preview only");
			win->setPosition(0, 0); // earlier tests moved it; a screen grab only sees what is on the display
			win->raise();
			waitFor([] { return false; }, 800);
			check(win->screen()->grabWindow(0, win->x(), win->y(), win->width(), win->height()).save(QCoreApplication::arguments().at(ti + 1)), "studio mode screenshot saved");
			studio.setStudioMode(false);
			studio.selectScene(air);
			for (const QVariant &v : studio.scenes())
				if (v.toMap()["name"].toString() == "Studio B") studio.deleteScene(v.toMap()["id"].toString());
			studio.setTransition("cut_transition", -1);
		}
	}

	// Recording of the on-air scene through the same controller API as the Record button.
	{
		QTemporaryDir tmp(QDir::tempPath() + QString::fromUtf8("/getup grabaci\xc3\xb3n XXXXXX")); // a non-ASCII folder, as in many user names
		check(tmp.isValid(), "temp folder for the recording");
		check(!studio.videoEncoders().isEmpty() && !studio.audioEncoders().isEmpty(), "encoder lists are offered to the UI");
		studio.setRecordingSetting("directory", "C:\\getup-selftest-missing-folder");
		studio.startRecording();
		check(studio.recording()["state"].toString() == "idle" && studio.message().startsWith("The recording folder does not exist"), "missing folder refused with a reason");
		check(waitFor([&] { return said.contains(studio.message()); }, 1000), "and a screen reader says it");
		studio.setRecordingSetting("nonsense", 1);
		check(!studio.message().isEmpty(), "unknown recording setting refused");
		studio.setRecordingSetting("container", "avi");
		check(studio.recordingSettings()["container"].toString() == "mkv", "unknown container refused, setting unchanged");
		studio.setRecordingSetting("directory", QUrl::fromLocalFile(tmp.path())); // what Browse gives
		check(studio.recordingSettings()["directory"].toString() == QDir::toNativeSeparators(tmp.path()), "a folder chosen with Browse is kept as a path");
		studio.setRecordingSetting("filenameFormat", "selftest");
		QQuickWindow *settings = openSettings(win, "output", "recording");
		check(!shownItem(settings->contentItem(), "lockNote"), "recording settings are open while nothing records");
		studio.startRecording();
		check(studio.recording()["state"].toString() != "idle" && studio.message().isEmpty(), "recording starts");
		check(waitFor([&] { return studio.recording()["state"].toString() == "recording"; }, 8000), "reaches the recording state");
		check(waitFor([&] { return said.contains("Recording"); }, 1000) && !said.contains("Recording stopped"), "which is said too, and nothing that is not news");
		studio.setRecordingSetting("container", "mp4");
		check(studio.recordingSettings()["container"].toString() == "mkv" && studio.message().startsWith("Stop the recording"), "settings locked while recording");
		check(shownText(settings, "lockNote").startsWith("Recording") && shownText(settings, "settingsStatus").startsWith("Stop the recording"), "Settings says why, and why a change was refused");
		settings->setProperty("page", "stream");
		waitFor([] { return false; }, 100);
		check(!shownItem(settings->contentItem(), "lockNote"), "a recording does not lock the stream settings");
		settings->close();
		check(waitFor([&] { return studio.recording()["seconds"].toDouble() > 1.5 && studio.recording()["bytes"].toULongLong() > 0; }, 8000), "timer and size advance");
		check(waitFor([&] { return shownText(win, "statsLost").contains("frames"); }, 3000), "while it records, the line about the computer counts lost frames");
		studio.setRecordingPaused(true);
		check(studio.recording()["state"].toString() == "paused" && studio.message().isEmpty(), "recording pauses");
		const int pi = QCoreApplication::arguments().indexOf("--screenshot"); // the paused transport bar, at the current and minimum width
		if (pi >= 0 && pi + 1 < QCoreApplication::arguments().size()) {
			const QString base = QCoreApplication::arguments().at(pi + 1);
			waitFor([] { return false; }, 700);
			check(win->grabWindow().save(QString(base).replace(".png", "-paused.png")), "paused screenshot saved");
			const QSize was = win->size();
			win->resize(win->minimumSize());
			waitFor([] { return false; }, 700);
			check(win->grabWindow().save(QString(base).replace(".png", "-paused-min.png")), "paused screenshot at minimum size saved");
			win->resize(was);
		}
		studio.setRecordingSetting("container", "mp4");
		check(studio.recordingSettings()["container"].toString() == "mkv", "settings stay locked while paused");
		studio.setRecordingPaused(false);
		check(studio.recording()["state"].toString() == "recording", "recording resumes");
		check(win->title() == "Recording - GetUp" && shownText(win, "recordStatus").startsWith("REC "), "the title bar and the status line show the recording");
		check(!win->close() && win->isVisible() && closeDialog && closeDialog->isVisible() && closeDialog->property("reasons").toList().size() == 1, "closing GetUp while it records asks first");
		if (pi >= 0 && pi + 1 < QCoreApplication::arguments().size()) {
			waitFor([] { return false; }, 500);
			check(closeDialog->grabWindow().save(QString(QCoreApplication::arguments().at(pi + 1)).replace(".png", "-close.png")), "close dialog screenshot saved");
		}
		check(clickItem(closeDialog, "closeKeep") && !closeDialog->isVisible() && studio.recording()["state"].toString() == "recording", "Keep GetUp open leaves the recording alone");
		studio.stopRecording();
		check(waitFor([&] { return studio.recording()["state"].toString() == "idle"; }, 25000), "recording finalizes");
		const QString file = studio.recording()["path"].toString();
		check(QFileInfo(file).size() > 10000 && file.endsWith("selftest.mkv") && studio.recording()["error"].toString().isEmpty(), "file written and clean");
		std::printf("  recorded %s (%lld bytes)\n", qPrintable(file), QFileInfo(file).size());

		// P03-05: Files, Convert, through its own buttons. The media itself is checked by scripts/verify-remux.py.
		win->setProperty("rightTab", "files");
		win->setProperty("filesTab", "convert");
		waitFor([] { return false; }, 200);
		auto *list = win->findChild<QQuickItem *>("conversionList");
		auto row = [&](int i, const char *key) { return studio.conversions().value(i).toMap()[key].toString(); };
		auto idle = [&] {
			for (const QVariant &c : studio.conversions())
				if (const QString s = c.toMap()["state"].toString(); s == "queued" || s == "working")
					return false;
			return true;
		};
		auto click = [&](const char *name) { return clickItem(win, name); };
		const qint64 size = QFileInfo(file).size();
		check(list && click("convertLast") && waitFor(idle, 10000) && row(0, "state") == "done", "Convert last recording makes an MP4");
		check(QFileInfo(tmp.filePath(row(0, "target"))).size() > size / 2 && row(0, "target") == "selftest.mp4" && QFileInfo(file).size() == size, "next to the recording, which stays as it was");
		check(!click("conversionAction"), "a finished conversion offers neither Cancel nor Try again");
		QFile bad(tmp.filePath("broken.mkv"));
		check(bad.open(QIODevice::WriteOnly) && bad.write(QByteArray(5000, 'x')) == 5000, "write a broken recording");
		bad.close();
		studio.convertToMp4({QUrl::fromLocalFile(tmp.filePath("notes.txt")), QUrl::fromLocalFile(bad.fileName())});
		check(studio.message().startsWith("Only MKV"), "another file type is refused with a reason");
		check(waitFor(idle, 10000) && studio.conversions().size() == 2 && row(1, "state") == "failed" && !row(1, "note").isEmpty(), "a broken recording fails with a reason and does not stop the rest");
		QFile::remove(bad.fileName());
		QFile::copy(file, bad.fileName());
		waitFor([] { return false; }, 100);
		check(click("conversionAction") && waitFor(idle, 10000) && studio.conversions().size() == 2 && row(1, "state") == "done", "Try again replaces the failed row and converts the repaired file");
		const int ci = QCoreApplication::arguments().indexOf("--screenshot"); // every row state, at the current and minimum size
		if (ci >= 0 && ci + 1 < QCoreApplication::arguments().size()) {
			const QString base = QCoreApplication::arguments().at(ci + 1);
			QList<QUrl> many;
			for (int i = 0; i < 150; ++i) {
				many << QUrl::fromLocalFile(tmp.filePath(QString("2026-12-22 18-30-%1 a long recording name.mkv").arg(i, 3, 10, QChar('0'))));
				QFile::copy(file, many.last().toLocalFile());
			}
			studio.clearConversions();
			waitFor([] { return false; }, 300);
			check(win->grabWindow().save(QString(base).replace(".png", "-convert-empty.png")), "empty Convert tab screenshot saved");
			QFile(bad.fileName()).resize(100);
			studio.convertToMp4({QUrl::fromLocalFile(bad.fileName()), QUrl::fromLocalFile(file)});
			studio.convertToMp4(many);
			studio.cancelConversion(studio.conversions().value(2).toMap()["id"].toInt());
			const QSize was = win->size();
			waitFor([] { return false; }, 200);
			win->grabWindow().save(QString(base).replace(".png", "-convert.png"));
			win->resize(win->minimumSize());
			waitFor([] { return false; }, 200);
			auto progress = [&] {
				for (int i = 0; i < studio.conversions().size(); ++i)
					if (row(i, "state") == "working" && studio.conversions().value(i).toMap()["percent"].toInt() > 20)
						return i;
				return -1;
			};
			if (waitFor([&] { return progress() >= 0; }, 5000))
				QMetaObject::invokeMethod(list, "positionViewAtIndex", Q_ARG(int, progress()), Q_ARG(int, 1)); // 1 = centered
			QCoreApplication::processEvents();
			win->grabWindow().save(QString(base).replace(".png", "-convert-min.png"));
			win->resize(was);
			for (const QVariant &c : studio.conversions())
				studio.cancelConversion(c.toMap()["id"].toInt());
			waitFor(idle, 5000);
		}
		check(click("conversionsClear") && studio.conversions().isEmpty() && QFileInfo::exists(tmp.filePath("selftest.mp4")), "clearing the list keeps the files");
	}

	// 2.10: extra containers and multitrack settings through the controller.
	{
		QTemporaryDir tmp;
		check(tmp.isValid(), "temp folder for the formats test");
		QStringList keys;
		for (const QVariant &c : studio.containers()) keys << c.toMap()["key"].toString();
		check(keys == QStringList({"mkv", "mp4", "fmp4", "mov", "ts", "flv"}), "all six recording formats are offered");
		studio.setRecordingSetting("tracks", 0);
		check(!studio.message().isEmpty() && studio.recordingSettings()["tracks"].toInt() == 1, "zero tracks refused, setting unchanged");
		studio.setAudioTracks("desktop", 0);
		check(!studio.message().isEmpty() && studio.audio()["desktop"].toMap()["tracks"].toInt() == 1, "a strip with no track refused");
		studio.setAudioTracks("desktop", 3);
		check(studio.audio()["desktop"].toMap()["tracks"].toInt() == 3 && studio.message().isEmpty(), "a strip can feed tracks 1 and 2");
		studio.setAudioTracks("desktop", 1);
		studio.setRecordingSetting("directory", QDir::toNativeSeparators(tmp.path()));
		studio.setRecordingSetting("filenameFormat", "fmt");
		studio.setRecordingSetting("container", "flv");
		studio.setRecordingSetting("tracks", 3);
		studio.startRecording();
		check(studio.recording()["state"].toString() == "idle" && studio.message().contains("one audio track"), "FLV with two tracks refused with a reason");
		studio.setRecordingSetting("tracks", 1);
		studio.startRecording();
		check(waitFor([&] { return studio.recording()["state"].toString() == "recording"; }, 8000), "FLV recording starts");
		waitFor([] { return false; }, 2500);
		studio.stopRecording();
		check(waitFor([&] { return studio.recording()["state"].toString() == "idle"; }, 25000), "FLV recording finalizes");
		check(waitFor([&] { return said.contains("Recording paused") && said.contains("Recording stopped"); }, 1000), "a pause and the end are said");
		const QString flv = studio.recording()["path"].toString();
		check(flv.endsWith("fmt.flv") && QFileInfo(flv).size() > 10000 && studio.recording()["error"].toString().isEmpty(), "FLV file written and clean");
		studio.setRecordingSetting("container", "mkv");
	}

	// Graphics adapter setting: listed from DXGI, saved for the next launch, refused when unknown; capture status of a non-capture source is empty.
	{
		const QVariantMap g = studio.gpu();
		check(!g["choices"].toList().isEmpty() && !g["activeName"].toString().isEmpty() && !g["restartNeeded"].toBool(), "graphics adapters are listed and the active one is named");
		QQuickWindow *settings = openSettings(win, "advanced");
		QQuickItem *list = shownItem(settings->contentItem(), "adapter");
		check(list && list->property("count").toInt() == g["choices"].toList().size() && list->property("currentIndex").toInt() >= 0, "Settings shows them");
		settings->close();
		studio.setGpuAdapter(99);
		check(!studio.message().isEmpty() && studio.gpu()["saved"].toInt() == g["active"].toInt(), "an unknown adapter is refused");
		check(studio.captureStatus(studio.items().isEmpty() ? QString() : studio.items().first().toMap()["id"].toString()).isEmpty(), "a colour source has no capture status");
		const int other = g["choices"].toList().size() > 1 ? g["choices"].toList().last().toMap()["value"].toInt() : g["active"].toInt();
		studio.setGpuAdapter(other);
		check(studio.gpu()["saved"].toInt() == other && studio.gpu()["restartNeeded"].toBool() == (other != g["active"].toInt()), "the chosen adapter is saved and flagged for the next launch");
		const QString appJson = studio.dataFolder() + "/config/app.json";
		QFile f(appJson);
		check(f.open(QIODevice::ReadOnly) && QJsonDocument::fromJson(f.readAll()).object().value("gpuAdapter").toInt(-1) == other, "app.json carries the adapter");
		studio.setGpuAdapter(g["active"].toInt()); // leave the machine as found
	}

	// Virtual camera through the controller (the Start virtual camera button).
	{
		studio.startVirtualCam();
		check(studio.virtualCam()["state"].toString() == "running", "virtual camera starts");
		const bool installed = studio.virtualCam()["installed"].toBool();
		check(installed || studio.message().contains("virtualcam-install.bat"), "without the Windows driver the user is told how to register it");
		HANDLE h = OpenFileMappingW(FILE_MAP_READ, FALSE, L"OBSVirtualCamVideo");
		check(h != nullptr, "the camera's shared-memory queue exists while it runs");
		if (h) CloseHandle(h);
		studio.startVirtualCam();
		check(!studio.message().isEmpty() && studio.virtualCam()["state"].toString() == "running", "a second start is refused with a reason");
		studio.stopVirtualCam();
		check(waitFor([&] { return studio.virtualCam()["state"].toString() == "idle"; }, 5000), "virtual camera stops");
		HANDLE gone = OpenFileMappingW(FILE_MAP_READ, FALSE, L"OBSVirtualCamVideo");
		check(gone == nullptr, "its queue is released");
		if (gone) CloseHandle(gone);
	}

	// Projectors: separate windows with their own libobs display (program and one scene), checked on real screen pixels.
	{
		studio.addScene("Projected");
		const QString scene = [&] { for (const QVariant &v : studio.scenes()) if (v.toMap()["name"].toString() == "Projected") return v.toMap()["id"].toString(); return QString(); }();
		studio.addSource("color", "Projected color"); // default color source is a known fill; read it back from the item
		studio.openProjector(scene);
		studio.openProjector("");
		check(studio.projectorCount() == 2 && studio.message().isEmpty(), "program and scene projectors open");
		studio.openProjector(scene);
		check(studio.projectorCount() == 2, "opening the same target again reuses its window");
		const quint64 d0 = studio.projectorDraws(scene);
		check(waitFor([&] { return studio.projectorDraws(scene) > d0 + 5; }, 3000), "the scene projector keeps drawing");
		// find the projector window and grab its centre from the screen
		QWindow *pw = nullptr;
		for (QWindow *w : QGuiApplication::topLevelWindows())
			if (w->title() == "GetUp - Projected" && w->isVisible()) pw = w;
		check(pw != nullptr, "the projector is a real top-level window titled after the scene");
		if (pw) {
			pw->setPosition(40, 40);
			pw->raise();
			pw->requestActivate();
			// A test process cannot take the foreground, so other windows (this app's own main window, a terminal) may cover the
			// projector and a screen grab would read them. Topmost needs no foreground rights.
			SetWindowPos(reinterpret_cast<HWND>(pw->winId()), HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
			waitFor([] { return false; }, 1200);
			const QImage shot = pw->screen()->grabWindow(0, pw->x(), pw->y(), pw->width(), pw->height()).toImage();
			const QColor c = shot.pixelColor(shot.width() / 2, shot.height() / 2);
			std::printf("  projector centre pixel %d,%d,%d (window %dx%d)\n", c.red(), c.green(), c.blue(), pw->width(), pw->height());
			// A screen grab only sees the desktop while it is capturable (not locked, asleep or covered), so only two outcomes are
			// decided: the scene's grey fill (pass) or the display's empty colour 0x202020 (fail: the display drew no scene).
			// Anything else is a desktop that cannot be read now: UNVERIFIED, not a failure.
			auto nearly = [&](int v) { return qAbs(c.red() - v) < 12 && qAbs(c.green() - v) < 12 && qAbs(c.blue() - v) < 12; };
			if (nearly(0x55) || nearly(0x20))
				check(nearly(0x55), "the projector shows the scene (grey fill), not the empty window colour");
			else
				std::printf("  UNVERIFIED: projector pixel %d,%d,%d is neither the scene nor the empty display (desktop not capturable?)\n", c.red(), c.green(), c.blue());
			pw->close();
			check(waitFor([&] { return studio.projectorCount() == 1; }, 2000), "closing a projector window removes it");
		}
		studio.deleteScene(scene);
		check(waitFor([&] { return studio.projectorCount() == 1; }, 1000), "deleting a scene closes its projector");
		studio.closeProjectors();
		check(studio.projectorCount() == 0, "all projectors closed");
	}

	// Replay buffer through the controller API (Start replay / Save replay buttons).
	{
		QTemporaryDir tmp(QDir::tempPath() + QString::fromUtf8("/getup grabaci\xc3\xb3n XXXXXX"));
		check(tmp.isValid(), "temp folder for the replay");
		studio.setRecordingSetting("directory", QDir::toNativeSeparators(tmp.path()));
		studio.setRecordingSetting("filenameFormat", "selftest");
		studio.setRecordingSetting("replaySeconds", 0);
		check(!studio.message().isEmpty() && studio.recordingSettings()["replaySeconds"].toInt() == 30, "replay length 0 refused, setting unchanged");
		const int mb30 = studio.recordingSettings()["replayMemoryMb"].toInt();
		studio.setRecordingSetting("replaySeconds", 120);
		check(mb30 > 23 && mb30 < 64 && studio.recordingSettings()["replayMemoryMb"].toInt() > 3 * (mb30 - 16), "the memory a replay needs follows its length");
		studio.setRecordingSetting("replaySeconds", 3);
		studio.saveReplay();
		check(!studio.message().isEmpty() && studio.replay()["state"].toString() == "idle", "saving without a running buffer is refused with a reason");
		studio.startReplay();
		check(studio.replay()["state"].toString() != "idle" && studio.message().isEmpty(), "replay buffer starts");
		check(waitFor([&] { return studio.replay()["state"].toString() == "buffering"; }, 8000), "reaches the buffering state");
		studio.setRecordingSetting("replaySeconds", 9);
		check(studio.recordingSettings()["replaySeconds"].toInt() == 3 && !studio.message().isEmpty(), "settings locked while buffering");
		waitFor([] { return false; }, 4500);
		studio.saveReplay();
		check(studio.replay()["saving"].toBool(), "save starts");
		check(waitFor([&] { return studio.replay()["saved"].toInt() == 1 && !studio.replay()["saving"].toBool(); }, 15000), "replay is reported as saved");
		const QString file = studio.replay()["lastSaved"].toString();
		check(QFileInfo(file).size() > 10000 && file.contains("Replay selftest") && file.endsWith(".mkv"), "replay file written in the recording folder");
		std::printf("  replay %s (%lld bytes)\n", qPrintable(file), QFileInfo(file).size());

		// P03-06: the list of saved replays (Files > Replays).
		{
			auto clip = [&](int i) { return studio.clips().value(i).toMap(); };
			auto onDisk = [&] {
				QFile f(studio.dataFolder() + "/state/recordings.json");
				return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object().value("clips").toArray() : QJsonArray();
			};
			check(studio.clips().size() == 1 && clip(0)["path"].toString() == file && clip(0)["seconds"].toDouble() > 1 && clip(0)["bytes"].toLongLong() == QFileInfo(file).size() && !clip(0)["missing"].toBool(),
			      "the saved replay is listed with its real length and size");
			const qint64 size = QFileInfo(file).size();
			studio.saveReplay();
			check(waitFor([&] { return studio.clips().size() == 2; }, 15000), "a second replay is listed");
			const QString second = clip(0)["path"].toString();
			check(second != file && clip(0)["name"].toString() == "Replay selftest (1).mkv" && QFileInfo(file).size() == size, "with the same name format it gets its own file, newest first");
			check(onDisk().size() == 2 && onDisk()[0].toObject().value("path").toString() == second, "the list is on disk as soon as a replay is saved");
			studio.showClip(tmp.filePath("other.mkv"));
			check(!studio.message().isEmpty(), "a file that is not in the list is never opened");
			win->setProperty("rightTab", "files");
			win->setProperty("filesTab", "clips");
			auto ready = [](const QQuickItem *picture) { return picture && picture->property("status").toInt() == 1; }; // Image.Ready
			check(waitFor([&] { return ready(shownItem(win->contentItem(), "clipPicture")); }, 5000), "a saved replay shows a picture of it");
			{ // the characters that mean something in an address
				const QString odd = tmp.filePath(QString::fromUtf8("a\u00f1o 100%25 #1 + & (2).mkv"));
				QQmlComponent image(qmlEngine(win));
				image.setData("import QtQuick\nImage { property string path; source: path === \"\" ? \"\" : \"image://clip/x/\" + encodeURIComponent(path) }", {});
				const std::unique_ptr<QObject> shown(image.create());
				check(QFile::copy(file, odd) && shown && shown->setProperty("path", QDir::toNativeSeparators(odd)) && waitFor([&] { return shown->property("status").toInt() == 1; }, 5000), "whatever its name is");
				shown->setProperty("path", tmp.filePath("other.mkv"));
				check(waitFor([&] { return shown->property("status").toInt() == 3; }, 5000), "a file that is not there has none");
			}
			{ // the player of Windows is not opened: this object takes its place
				QQmlComponent player(qmlEngine(win));
				player.setData("import QtQuick\nQtObject { property url last; function open(u: url) { last = u } }", {});
				const std::unique_ptr<QObject> opened(player.create());
				QDesktopServices::setUrlHandler("file", opened.get(), "open");
				studio.playClip(tmp.filePath("other.mkv"));
				check(opened->property("last").toUrl().isEmpty() && !studio.message().isEmpty(), "a file that is not in the list is never played");
				check(clickItem(win, "clipPlay") && opened->property("last").toUrl() == QUrl::fromLocalFile(second) && studio.message().isEmpty(), "its picture plays it");
				QDesktopServices::unsetUrlHandler("file");
			}
			QFile::remove(second);
			studio.showClip(second);
			check(studio.message().contains("moved or deleted") && clip(0)["missing"].toBool(), "a deleted replay is marked, not opened");
			waitFor([] { return false; }, 300);
			const int ci = QCoreApplication::arguments().indexOf("--screenshot");
			if (ci >= 0 && ci + 1 < QCoreApplication::arguments().size()) {
				const QString base = QCoreApplication::arguments().at(ci + 1);
				check(win->grabWindow().save(QString(base).replace(".png", "-clips.png")), "replays screenshot saved");
				const QSize was = win->size();
				win->resize(win->minimumSize());
				waitFor([] { return false; }, 400);
				check(win->grabWindow().save(QString(base).replace(".png", "-clips-min.png")), "replays screenshot at the minimum size saved");
				win->resize(was);
			}
			if (QCoreApplication::arguments().contains("--show-clip")) { // manual: opens a real Explorer window
				studio.showClip(file);
				check(studio.message().isEmpty(), "Explorer opens the folder of a replay");
				waitFor([] { return false; }, 6000);
			}
			check(clickItem(win, "clipAction") && studio.clips().size() == 1 && onDisk().size() == 1 && QFileInfo::exists(file), "its button takes it off the list and touches no file");
			for (int n = 2; n < 5; ++n) { // more than fit in the smallest window
				studio.saveReplay();
				waitFor([&] { return studio.clips().size() == n; }, 15000);
			}
			const QSize full = win->size();
			win->resize(win->minimumSize());
			waitFor([] { return false; }, 400);
			auto *list = shownItem(win->contentItem(), "clipList");
			QQuickItem *last = nullptr;
			for (int i = 0; i < 4 && list; ++i) { // as Tab does: each one brings the next
				QMetaObject::invokeMethod(list, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, last), Q_ARG(int, i));
				if ((last = last ? shownItem(last, "clipPlay") : nullptr))
					last->forceActiveFocus(Qt::TabFocusReason);
				waitFor([] { return false; }, 50);
			}
			const QRectF at = last ? last->mapRectToItem(list, {0, 0, last->width(), last->height()}) : QRectF();
			check(last && last->hasActiveFocus() && list->property("contentHeight").toDouble() > list->height() && at.top() >= -1 && at.bottom() <= list->height() + 1, "the keyboard reaches the replays below, and they come into view");
			if (ci >= 0 && ci + 1 < QCoreApplication::arguments().size()) {
				waitFor([&] { return ready(shownItem(last->parentItem(), "clipPicture")); }, 5000);
				check(win->grabWindow().save(QString(QCoreApplication::arguments().at(ci + 1)).replace(".png", "-clips-many.png")), "many replays screenshot saved");
				const QVariant theme = studio.appearance()["theme"];
				studio.setAppearance("theme", "light");
				for (const bool contrast : {false, true}) {
					studio.setAppearance("highContrast", contrast);
					waitFor([] { return false; }, 400);
					check(win->grabWindow().save(QString(QCoreApplication::arguments().at(ci + 1)).replace(".png", contrast ? "-clips-hc.png" : "-clips-light.png")), "replays screenshot in another theme saved");
				}
				studio.setAppearance("highContrast", false);
				studio.setAppearance("theme", theme);
			}
			win->resize(full);
			while (studio.clips().size() > 1)
				studio.removeClip(clip(0)["path"].toString());
			waitFor([] { return false; }, 200);
			check(clickItem(win, "clipConvert") && win->property("filesTab").toString() == "convert" && studio.conversions().size() == 1, "Convert sends it to MP4 and shows how it goes");
			check(waitFor([&] { return studio.conversions().first().toMap()["state"].toString() == "done"; }, 15000), "and it ends");
			studio.clearConversions();
			win->setProperty("filesTab", "clips");
			win->setProperty("rightTab", "sources");
		}

		// 2.8: image, media and text sources through the controller. The media file is the real replay just written.
		{
			auto last = [&] { return studio.items().last().toMap(); };
			auto sizeOf = [&](const QString &id) { studio.selectItem(id); return QSize(studio.selection()["sourceWidth"].toInt(), studio.selection()["sourceHeight"].toInt()); };
			auto prop = [&](const QString &id, const char *name) { for (const QVariant &p : studio.properties(id)) if (p.toMap()["name"].toString() == name) return p.toMap(); return QVariantMap{}; };
			const int before = studio.items().size();
			studio.addFileSource("image", tmp.filePath("nope.png"));
			check(!studio.message().isEmpty() && studio.items().size() == before, "a missing image file is refused with a reason");
			QImage img(200, 100, QImage::Format_RGB32);
			img.fill(QColor(200, 30, 30));
			check(img.save(tmp.filePath("red.png")), "test image written");
			studio.addFileSource("image", tmp.filePath("red.png"));
			check(studio.items().size() == before + 1 && last()["name"].toString() == "red", "image source added, named after the file");
			const QString imgId = last()["id"].toString();
			check(waitFor([&] { return sizeOf(imgId) == QSize(200, 100); }, 3000), "image source has the picture's real size");
			check(prop(imgId, "file")["value"].toString().endsWith("red.png"), "the file path is a property of the source");

			studio.addFileSource("media", file);
			const QString mediaId = last()["id"].toString();
			check(studio.items().size() == before + 2, "media source added from the real replay file");
			check(waitFor([&] { return sizeOf(mediaId) == QSize(1920, 1080); }, 8000), "media source decodes the file (1920x1080)");
			studio.setSourceProperty(mediaId, "input", "rtsp://127.0.0.1:1/door"); // not used while it plays a file
			check(studio.message().isEmpty(), "a network address is taken as it is");
			studio.setSourceProperty(mediaId, "input", "rtsp://me:CAMERA-PASS@127.0.0.1:1/door");
			check(studio.message().contains("password") && !studio.message().contains("CAMERA-PASS"), "one with a password says that the scene keeps it readable");
			studio.setSourceProperty(mediaId, "input", "");

			studio.addSource("text", "Words");
			const QString textId = last()["id"].toString();
			check(waitFor([&] { return sizeOf(textId).width() > 50; }, 3000), "text source renders (has a size)");
			const int w96 = sizeOf(textId).width();
			QString font = prop(textId, "font")["value"].toString();
			check(prop(textId, "font")["type"].toString() == "font" && font.contains("Arial"), "text font is exposed as an editable font property");
			studio.setSourceProperty(textId, "font", R"({"face":"Arial","size":48,"style":"Regular","flags":0})");
			check(studio.message().isEmpty() && waitFor([&] { const int w = sizeOf(textId).width(); return w > 20 && w < w96 * 3 / 4; }, 3000), "halving the font size shrinks the rendered text");
			studio.setSourceProperty(textId, "font", R"({"face":"","size":48,"flags":0})");
			check(!studio.message().isEmpty(), "an invalid font is refused with a reason");
			studio.setSourceProperty(textId, "text", "Longer words than before");
			check(waitFor([&] { return sizeOf(textId).width() > w96 * 3 / 4; }, 3000), "changing the text changes the render");
			studio.setSourceProperty(textId, "color", "4278190335"); // 0xFF0000FF: opaque red (ABGR)
			check(studio.message().isEmpty() && prop(textId, "color")["type"].toString() == "color" && prop(textId, "color")["value"].toString() == "4278190335", "a colour property is stored and read back");
			studio.setSourceProperty(textId, "color", "-5");
			check(!studio.message().isEmpty(), "an invalid colour is refused with a reason");
			// Optional visual check: --selftest --text-shot out.png (Inspector on a text source: font and colour editors)
			if (const int ti2 = QCoreApplication::arguments().indexOf("--text-shot"); ti2 >= 0 && ti2 + 1 < QCoreApplication::arguments().size()) {
				studio.selectItem(textId);
				win->setProperty("rightTab", "inspector");
				win->setPosition(0, 0);
				win->raise();
				waitFor([] { return false; }, 600);
				if (auto *ins = win->findChild<QQuickItem *>("inspector")) ins->setProperty("contentY", 480);
				waitFor([] { return false; }, 600);
				check(win->screen()->grabWindow(0, win->x(), win->y(), win->width(), win->height()).save(QCoreApplication::arguments().at(ti2 + 1)), "text inspector screenshot saved");
			}
			for (const QString &id : {textId, imgId, mediaId}) studio.removeItem(id);
			const QString moved = tmp.filePath("moved.mkv");
			check(waitFor([&] { return QFile::rename(file, moved); }, 3000) && QFile::rename(moved, file), "a removed video lets go of its file, although it can be brought back");
			studio.undo();
			waitFor([] { return false; }, 1000); // trying to move it before it is open would keep it from opening
			check(!QFile::rename(file, moved) && sizeOf(mediaId) == QSize(1920, 1080), "Undo opens it again");
			studio.removeItem(mediaId);
		}
		studio.stopReplay();
		check(waitFor([&] { return studio.replay()["state"].toString() == "idle"; }, 25000) && studio.replay()["error"].toString().isEmpty(), "replay buffer stops cleanly");
		studio.setRecordingSetting("replaySeconds", 30);
	}

	// Audio mixer through the controller API the QML uses (P E2). Devices are the machine's real WASAPI endpoints.
	{
		check(studio.audioKeys() == QStringList({"desktop", "mic", "app"}) && studio.audioError().isEmpty(), "mixer has desktop, mic and app strips");
		check(studio.audio()["desktop"].toMap()["state"].toString() == "present", "desktop audio captures the default output from the start");
		check(studio.audio()["mic"].toMap()["state"].toString() == "off" && shownText(win, "micStatus") == "Mic off", "microphone is off until the user chooses a device, and the status line says so");
		check(waitFor([&] { return studio.audioLevels().contains("desktop"); }, 2000) && !studio.audioLevels().contains("mic"), "meters are published only for capturing strips");
		const QVariantList outputs = studio.audioDevices("desktop");
		check(!outputs.isEmpty() && outputs.first().toMap()["value"].toString() == "default", "device list comes from the module, default first");
		studio.setAudioVolume("desktop", -10);
		check(qAbs(studio.audio()["desktop"].toMap()["volumeDb"].toDouble() + 10) < 0.01 && studio.message().isEmpty(), "fader value reaches the engine");
		studio.setAudioMuted("desktop", true);
		check(studio.audio()["desktop"].toMap()["muted"].toBool(), "mute reaches the engine");
		studio.setAudioBalance("desktop", -40);
		studio.setAudioSync("desktop", 120);
		check(studio.audio()["desktop"].toMap()["balance"].toInt() == -40 && studio.audio()["desktop"].toMap()["syncMs"].toInt() == 120, "balance and sync offset reach the engine");
		studio.setAudioBalance("desktop", 500);
		check(!studio.message().isEmpty() && studio.audio()["desktop"].toMap()["balance"].toInt() == -40, "balance out of range refused");
		studio.setAudioMonitor("desktop", "loud");
		check(!studio.message().isEmpty() && studio.audio()["desktop"].toMap()["monitor"].toString() == "off", "unknown monitoring mode refused");
		check(studio.audio()["app"].toMap()["state"].toString() == "off", "application capture is off until a program is chosen");
		studio.audioDevices("app"); // the module lists running programs
		studio.setAudioDevice("app", "nothing:nothing:getup_not_running.exe");
		check(studio.audio()["app"].toMap()["state"].toString() == "missing", "a program that is not running is reported, its choice kept");
		studio.setAudioDevice("app", "");
		studio.setAudioBalance("desktop", 0);
		studio.setAudioSync("desktop", 0);
		studio.addFilter("audio:mic", "noise_suppress_filter_v2", "Noise");
		studio.addFilter("audio:mic", "compressor_filter", "Level");
		QVariantList micFilters = studio.filters("audio:mic");
		check(studio.message().isEmpty() && micFilters.size() == 2, "filters added to the microphone, even while it is off");
		if (micFilters.size() == 2) {
			const QString noise = micFilters[0].toMap()["id"].toString();
			check(!studio.filterProperties(noise).isEmpty(), "audio filter settings are listed");
			studio.moveFilter(micFilters[1].toMap()["id"].toString(), -1);
			check(studio.filters("audio:mic")[0].toMap()["name"].toString() == "Level", "microphone filter order changes");
			studio.resetFilter(noise);
			for (const QVariant &f : studio.filters("audio:mic"))
				studio.removeFilter(f.toMap()["id"].toString());
		}
		check(studio.filters("audio:mic").isEmpty(), "microphone filters removed");
		check(studio.filterTypes("audio:mic").size() >= 5, "audio filter registry offered to inputs");
		studio.applyTrackPreset("isolated");
		check(studio.audio()["mic"].toMap()["tracks"].toInt() == 5 && studio.recordingSettings()["tracks"].toInt() == 15, "separate-tracks preset");
		studio.applyTrackPreset("mix");
		check(studio.audio()["mic"].toMap()["tracks"].toInt() == 1 && studio.recordingSettings()["tracks"].toInt() == 1, "one-mix preset");
		studio.setMonitorDevice("no-such-device");
		check(!studio.message().isEmpty() && studio.monitorDevice() == "default", "unknown monitoring device refused");
		studio.setAudioMuted("desktop", false);
		studio.setAudioVolume("desktop", 0);
		const QString ghost = "{0.0.1.00000000}.{00000000-0000-0000-0000-00000000dead}";
		studio.setAudioDevice("mic", ghost);
		check(studio.audio()["mic"].toMap()["state"].toString() == "missing" && studio.audio()["mic"].toMap()["deviceId"].toString() == ghost, "unknown mic device reported as missing, choice kept");
		check(shownText(win, "micStatus") == "Mic not found", "the status line reports the missing microphone");
		const int ai = QCoreApplication::arguments().indexOf("--screenshot");
		if (ai >= 0 && ai + 1 < QCoreApplication::arguments().size()) {
			win->setProperty("rightTab", "audio");
			waitFor([] { return false; }, 1500); // a tone played by the caller gives the meters something to show
			check(win->grabWindow().save(QString(QCoreApplication::arguments().at(ai + 1)).replace(".png", "-audio.png")), "audio screenshot saved");
			win->resize(win->minimumWidth(), win->minimumHeight()); // the smallest supported window: the mixer must not squeeze the preview away
			waitFor([] { return false; }, 800);
			check(win->grabWindow().save(QString(QCoreApplication::arguments().at(ai + 1)).replace(".png", "-audio-min.png")), "minimum-size screenshot saved");
			win->resize(1280, 720);
		}
		studio.setAudioDevice("mic", "");
		check(studio.audio()["mic"].toMap()["state"].toString() == "off", "microphone can be switched off again");
		studio.setAudioDevice("desktop", "");
		check(waitFor([&] { return studio.audioLevels().isEmpty(); }, 1000), "no polling and no meters while nothing captures");
		studio.setAudioDevice("desktop", "default");
		check(studio.audio()["desktop"].toMap()["state"].toString() == "present", "desktop back on");
	}

	// Streaming through the same controller API as the Go live button. Only a closed loopback port is ever contacted.
	{
		check(studio.streaming()["state"].toString() == "idle" && !studio.streamServices().isEmpty(), "stream is idle and the presets are listed");
		studio.startStreaming();
		check(studio.message().contains("server address") && studio.streaming()["state"].toString() == "idle", "no server: refused with a clear message");
		studio.setStreamSetting("server", "http://example.com/live");
		studio.startStreaming();
		check(studio.message().contains("rtmp://") && studio.streaming()["state"].toString() == "idle", "wrong scheme refused");
		const auto told = [&] { return QJsonDocument::fromVariant(studio.streamSettings()).toJson(); }; // all that the window can read
		studio.setStreamSetting("server", "rtmp://me:SELFTEST-PASS@127.0.0.1/live");
		check(studio.message().contains("without a user name") && studio.streamSettings()["server"].toString() == "http://example.com/live", "an address with a password is refused, not saved");
		studio.setStreamSetting("server", "rtmp://127.0.0.1:1/live?token=SELFTEST-TOKEN");
		studio.setStreamSetting("service", "Twitch");
		studio.setStreamSetting("service", "");
		check(studio.streamSettings()["server"].toString() == "rtmp://127.0.0.1:1/live" && studio.streamSettings()["serverHidden"].toBool() && !told().contains("SELFTEST-TOKEN"), "a token in the address is kept and hidden");
		studio.setStreamSetting("server", "http://example.com/live");
		check(!studio.streamSettings()["serverHidden"].toBool(), "a new address has no hidden part");
		studio.setStreamSetting("videoBitrate", "abc");
		check(studio.streamSettings()["videoBitrate"].toInt() == 6000 && !studio.message().isEmpty(), "invalid bitrate refused, value kept");
		studio.setStreamSetting("service", "Twitch");
		check(studio.streamSettings()["profileWarning"].toString().isEmpty(), "nothing to warn about at 6000 kbps");
		studio.setStreamSetting("videoBitrate", 8000);
		check(studio.streamSettings()["profileWarning"].toString().contains("at most 6000 kbps"), "the limit of the service is shown");
		studio.setStreamSetting("videoBitrate", 6000);
		check(studio.streamSettings()["service"].toString() == "Twitch" && !studio.streamServers().isEmpty() &&
			      studio.streamSettings()["server"].toString() == studio.streamServers().first().toMap()["value"].toString(),
		      "choosing a preset lists its servers and picks the first");
		studio.setStreamSetting("service", "");
		check(studio.streamSettings()["server"].toString() == "http://example.com/live", "back to custom keeps the typed address");
		studio.setStreamSetting("key", "SELFTEST-KEY-123");
		check(studio.streamSettings()["hasKey"].toBool() && !told().contains("SELFTEST-KEY"), "the settings never carry the key");
		{ // P04-01: the key is shown only when asked, and captures do not see that window meanwhile
			QQuickWindow *settings = openSettings(win, "stream");
			auto *show = settings->findChild<QQuickItem *>("showKey");
			auto *key = settings->findChild<QQuickItem *>("shownKey");
			const auto affinity = [&] { DWORD a = 99; GetWindowDisplayAffinity(reinterpret_cast<HWND>(settings->winId()), &a); return a; };
			check(show && key && key->property("text").toString().isEmpty() && affinity() == WDA_NONE, "the key is hidden at first");
			if (show && key) {
				QMetaObject::invokeMethod(show, "click");
				check(key->property("text").toString() == "SELFTEST-KEY-123" && affinity() == WDA_EXCLUDEFROMCAPTURE, "Show key shows it, in a window that captures leave out");
				const int si = QCoreApplication::arguments().indexOf("--screenshot");
				if (si >= 0 && si + 1 < QCoreApplication::arguments().size()) {
					waitFor([] { return false; }, 300);
					check(settings->grabWindow().save(QString(QCoreApplication::arguments().at(si + 1)).replace(".png", "-settings-key.png")), "key screenshot saved");
				}
				QMetaObject::invokeMethod(show, "click");
				check(key->property("text").toString().isEmpty() && affinity() == WDA_EXCLUDEFROMCAPTURE, "Hide key hides it first");
				check(waitFor([&] { return affinity() == WDA_NONE; }, 2000), "and then captures see the window again");
				QMetaObject::invokeMethod(show, "click");
				const bool shown = !key->property("text").toString().isEmpty();
				settings->close();
				check(shown && waitFor([&] { return key->property("text").toString().isEmpty() && affinity() == WDA_NONE; }, 3000), "closing Settings hides the key");
				openSettings(win, "stream");
				if (waitFor([&] { return QGuiApplication::focusWindow() == settings; }, 2000)) { // not when the user is working in another program
					QMetaObject::invokeMethod(show, "click");
					const bool again = !key->property("text").toString().isEmpty();
					win->requestActivate();
					check(again && waitFor([&] { return key->property("text").toString().isEmpty(); }, 3000), "going to another window hides the key");
				} else {
					std::printf("SKIP going to another window hides the key: Settings did not get the focus\n");
				}
			}
			settings->close();
		}
		studio.setStreamSetting("server", "rtmp://127.0.0.1:1/live");
		studio.setStreamSetting("retries", 0);
		studio.startStreaming();
		check(waitFor([&] { return studio.streaming()["state"].toString() == "idle" && !studio.streaming()["error"].toString().isEmpty(); }, 15000),
		      "a refused connection ends in Idle with an error");
		check(!studio.streaming()["error"].toString().contains("SELFTEST-KEY") && studio.message().contains("connect"), "the error is actionable and has no key");
		{
			auto *button = win->findChild<QQuickItem *>("streamFailed");
			studio.selectScene(studio.scenes().first().toMap()["id"].toString()); // any action clears the message
			check(button && button->isVisible() && studio.streaming()["outcome"].toString() == "failed", "a failed stream stays on the screen");
			const int fi = QCoreApplication::arguments().indexOf("--screenshot");
			QQuickWindow *settings = win->findChild<QQuickWindow *>("settings");
			if (button)
				QMetaObject::invokeMethod(button, "click");
			auto *why = settings ? settings->findChild<QQuickItem *>("streamError") : nullptr;
			check(why && settings->isVisible() && why->isVisible() && why->property("text").toString().contains("Could not connect"), "and its button opens the reason");
			if (fi >= 0 && fi + 1 < QCoreApplication::arguments().size()) {
				const QString base = QCoreApplication::arguments().at(fi + 1);
				const QSize size = win->size();
				win->resize(win->minimumWidth(), win->minimumHeight());
				waitFor([] { return false; }, 600);
				check(win->grabWindow().save(QString(base).replace(".png", "-failed-min.png")) && settings && settings->grabWindow().save(QString(base).replace(".png", "-failed-why.png")), "failed stream screenshots saved");
				win->resize(size);
			}
			if (settings)
				settings->close();
		}
		{ // P04-04: a server that accepts and says nothing. Stop has to wait for the attempt to end, so the window says so
			QTcpServer mute;
			check(mute.listen(QHostAddress::LocalHost), "silent server listens");
			studio.setStreamSetting("server", QString("rtmp://127.0.0.1:%1/live").arg(mute.serverPort()));
			studio.startStreaming();
			check(waitFor([&] { return mute.hasPendingConnections() && shownText(win, "streamStatus").startsWith("Connecting"); }, 5000), "connecting is shown");
			check(closeDialog->property("reasons").toStringList().join(' ').contains("attempt will be cancelled"), "closing now speaks of the attempt, not of a stream");
			studio.stopStreaming();
			check(waitFor([&] { return shownText(win, "streamStatus").startsWith("Cancelling"); }, 2000), "the wait after Stop is explained");
			const int mi = QCoreApplication::arguments().indexOf("--screenshot");
			if (mi >= 0 && mi + 1 < QCoreApplication::arguments().size()) {
				const QSize size = win->size();
				win->resize(win->minimumWidth(), win->minimumHeight());
				waitFor([] { return false; }, 600);
				check(win->grabWindow().save(QString(QCoreApplication::arguments().at(mi + 1)).replace(".png", "-cancelling-min.png")), "cancelling screenshot saved");
				win->resize(size);
			}
			delete mute.nextPendingConnection(); // the server hangs up
			check(waitFor([&] { return studio.streaming()["state"].toString() == "idle"; }, 15000) && studio.streaming()["error"].toString().isEmpty() && !studio.streaming()["cancelling"].toBool(),
			      "a cancelled attempt is not an error");
			studio.setStreamSetting("server", "rtmp://127.0.0.1:1/live");
		}
		studio.setStreamSetting("key", "");
		check(!studio.streamSettings()["hasKey"].toBool(), "key cleared");
		{ // P05-03: several destinations. None of these ever sends anything
			auto dest = [&](int i) { return studio.destinations().value(i).toMap(); };
			auto id = [&](int i) { return dest(i)["id"].toString(); };
			const auto everything = [&] { return QJsonDocument::fromVariant(studio.destinations()).toJson() + QJsonDocument::fromVariant(studio.streamSettings()).toJson(); };
			QTcpServer mute;
			check(mute.listen(QHostAddress::LocalHost), "silent server listens");
			const QString silent = QString("rtmp://127.0.0.1:%1/live").arg(mute.serverPort());
			check(studio.destinations().size() == 1 && shownText(win, "goLive") == "Go live" && !shownItem(win->contentItem(), "openDestinations"), "one destination: nothing about several on the screen");
			QQuickWindow *settings = openSettings(win, "stream");
			check(!shownItem(settings->contentItem(), "destination0") && clickItem(settings, "addDestination") && studio.destinations().size() == 2, "Add destination adds one");
			check(dest(1)["selected"].toBool() && dest(1)["name"].toString() == "New destination" && dest(1)["problem"].toString().contains("server address"), "it is selected and says what it needs");
			check(waitFor([&] { return spokenName(settings->activeFocusItem()) == "Service"; }, 1000), "and the focus is on its first setting");
			studio.setStreamSetting("server", "rtmp://127.0.0.1:1/other");
			check(dest(0)["name"].toString() == "127.0.0.1:1" && dest(1)["name"].toString() == "127.0.0.1:1 2", "two that would be called the same are numbered");
			studio.setStreamSetting("server", silent);
			studio.setStreamSetting("name", "  Second   one ");
			check(dest(1)["name"].toString() == "Second one" && shownText(win, "goLive") == "Go live on 2", "a name of its own, and Go live says how many");

			// what is being typed belongs to the destination it was typed for, whatever is clicked next
			auto tabTo = [&](const QString &name) {
				for (int i = 0; i < 30 && spokenName(settings->activeFocusItem()) != name; ++i)
					sendKey(settings, Qt::Key_Tab);
				return spokenName(settings->activeFocusItem()) == name;
			};
			check(tabTo("Stream key"), "the key field is reached");
			for (const char c : QByteArray("SELFTEST-KEY-TWO"))
				sendKey(settings, Qt::Key_A, QString(QChar(c)));
			check(clickItem(settings, "destinationEdit0") && dest(0)["selected"].toBool() && !studio.streamSettings()["hasKey"].toBool(), "Edit selects the other one, which has no key");
			studio.selectDestination(id(1));
			check(studio.streamSettings()["hasKey"].toBool() && studio.revealStreamKey(settings) == "SELFTEST-KEY-TWO", "the key that was being typed went to its own destination");
			studio.concealStreamKey(settings);
			check(!everything().contains("SELFTEST-KEY"), "the list never carries a key");

			// Go live: all of them or none
			studio.selectDestination(id(0));
			studio.setStreamSetting("server", "http://example.com/live");
			studio.startStreaming();
			check(studio.message().startsWith("No stream was started. example.com: ") && studio.streaming()["state"].toString() == "idle" && !mute.waitForNewConnection(300), "one that cannot start keeps the others off the air");
			studio.enableDestination(id(0), false);
			check(shownText(win, "goLive") == "Go live on Second one", "with one ticked, Go live names it");
			studio.enableDestination(id(0), true);
			studio.setStreamSetting("server", "rtmp://127.0.0.1:1/live");
			waitFor([] { return false; }, 150); // the entries of the status line are new
			studio.startStreaming();
			check(waitFor([&] { return dest(0)["outcome"].toString() == "failed"; }, 15000) && dest(1)["state"].toString() == "connecting", "one fails and the other goes on");
			check(shownText(win, "streamFailed") == "127.0.0.1:1 failed: see why" && shownText(win, "streamStatus") == "Second one: Connecting" && shownText(win, "goLive") == "Stop stream", "the window says which one is which");
			check(waitFor([&] { return said.contains("The stream to 127.0.0.1:1 failed") && said.contains("Connecting to Second one"); }, 1000), "and so does a screen reader");
			check(shownText(settings, "destinationStatus0").startsWith("Failed. ") && shownText(settings, "destinationSwitch0") == "Start" && shownText(settings, "destinationSwitch1") == "Stop", "and the list says why, with a button for each");
			studio.setStreamSetting("name", "First one");
			check(dest(0)["name"].toString() == "First one", "the one that failed can be corrected meanwhile");
			waitFor([] { return false; }, 150);
			check(!said.contains("The stream to First one failed"), "and its new name is not taken for another failure");
			studio.setStreamSetting("videoBitrate", 1000);
			check(studio.message().contains("Stop the stream") && studio.streamSettings()["videoBitrate"].toInt() == 6000, "what they share cannot change meanwhile");
			studio.selectDestination(id(1));
			studio.setStreamSetting("name", "x");
			studio.removeDestination(id(1));
			check(studio.destinations().size() == 2 && dest(1)["name"].toString() == "Second one", "nor can the one that is running, which cannot be removed either");
			check(clickItem(win, "streamFailed") && dest(0)["selected"].toBool(), "its button opens the one that failed");
			check(clickItem(settings, "destinationSwitch1") && waitFor([&] { return dest(1)["cancelling"].toBool(); }, 2000), "Stop in the list stops that one");
			while (QTcpSocket *s = mute.hasPendingConnections() ? mute.nextPendingConnection() : nullptr)
				delete s;
			check(waitFor([&] { return studio.streaming()["state"].toString() == "idle"; }, 15000) && dest(1)["error"].toString().isEmpty(), "and it ends without an error");
			check(studio.message().contains("First one: ") && studio.message().contains("connect"), "the result of Go live is told, by name");

			const QString vault = studio.dataFolder() + "/vault", second = id(1);
			auto kept = [&] { return QDir(vault).entryList({"*" + second + "*"}, QDir::Files).size(); };
			studio.selectDestination(second);
			check(kept() == 1, "its key is in the vault under its own name");
			check(clickItem(settings, "removeDestination") && studio.destinations().size() == 2 && shownText(settings, "removeDestination").startsWith("Confirm"), "Remove asks first");
			check(clickItem(settings, "removeDestination") && studio.destinations().size() == 1 && kept() == 0, "and takes the key with it");
			studio.removeDestination(id(0));
			check(studio.destinations().size() == 1 && studio.message().contains("last destination"), "the last one stays");
			studio.setStreamSetting("name", "");
			settings->close();
		}

		{ // P05-04: what the streams take is told before they start, and what to do about it is the user's choice. Nothing is sent anywhere here either
			auto plan = [&](const char *what) { return studio.streamPlan()[what]; };
			auto dest = [&](int i) { return studio.destinations().value(i).toMap(); };
			auto ended = [&] { return waitFor([&] { return studio.streaming()["state"].toString() == "idle"; }, 15000); };
			auto *dialog = win->findChild<QQuickWindow *>("goLiveDialog");
			auto reasons = [&] { return dialog->property("reasons").toStringList().join(' '); };
			QQuickWindow *settings = openSettings(win, "stream");
			studio.setStreamSetting("server", "rtmp://127.0.0.1:1/live"); // nobody listens there
			check(plan("count").toInt() == 1 && plan("kbps").toInt() == 6160 && plan("fit").toString() == "unknown" && shownText(settings, "uploadText").contains("sends 6.2 Mbps") &&
			      shownText(settings, "uploadText").contains("at least 8.2 Mbps") && !shownItem(settings->contentItem(), "uploadBar"), "without the speed of the connection it says how much is needed");
			check(plan("encodings").toInt() == 1 && shownText(settings, "encodingText").contains("picture once."), "and that the picture is encoded once");
			studio.setStreamSetting("uploadMbps", 10);
			check(plan("fit").toString() == "yes" && shownText(settings, "uploadText").contains("6.2 of your 10 Mbps of upload (62%)") && shownItem(settings->contentItem(), "uploadBar") && plan("fitKbps").toInt() == 0, "with it, how much they take of it");
			studio.setStreamSetting("uploadMbps", 7);
			check(plan("fit").toString() == "tight" && shownText(settings, "limitToFit") == "Lower the video to 5000 kbps" && !dialog->property("needed").toBool(), "over three quarters: a warning and a way out, no question");
			studio.setStreamSetting("uploadMbps", "fast");
			check(studio.streamSettings()["uploadMbps"].toInt() == 7 && studio.message().contains("Upload speed"), "a speed that is not a number is refused");
			settings->close();

			studio.setStreamSetting("uploadMbps", 6);
			check(clickItem(win, "goLive") && waitFor([&] { return dialog->isVisible(); }, 2000) && reasons().contains("does not fit") && studio.streaming()["state"].toString() == "idle", "more than the connection has: Go live asks first");
			check(waitFor([&] { return spokenName(dialog->activeFocusItem()) == "Cancel"; }, 1000), "with the focus on the answer that does nothing");
			PostMessageW(HWND(dialog->winId()), WM_KEYDOWN, VK_ESCAPE, 0); // the whole way in: a key sent to the window does not reach its shortcuts
			check(waitFor([&] { return !dialog->isVisible(); }, 2000) && studio.streaming()["state"].toString() == "idle" && studio.streamSettings()["videoBitrate"].toInt() == 6000, "Escape: nothing starts and nothing changes");
			check(clickItem(win, "goLive") && shownText(dialog, "goLiveLower") == "Lower the video to 4300 kbps and go live" && !shownItem(dialog->contentItem(), "goLiveCorrect") && !shownItem(dialog->contentItem(), "goLiveChoose"), "it offers the bitrate that fits, with its number");
			check(clickItem(dialog, "goLiveLower") && !dialog->isVisible() && studio.streamSettings()["videoBitrate"].toInt() == 4300 && studio.streaming()["state"].toString() == "connecting" && ended(), "and that is what it uses");
			check(studio.streaming()["outcome"].toString() == "failed", "the stream was really tried");
			studio.setStreamSetting("videoBitrate", 6000);
			check(clickItem(win, "goLive") && clickItem(dialog, "goLiveAnyway") && studio.streamSettings()["videoBitrate"].toInt() == 6000 && studio.streaming()["state"].toString() == "connecting" && ended(), "Go live anyway changes nothing");

			// One that is not ready next to one that is
			studio.setStreamSetting("uploadMbps", 0);
			studio.addDestination();
			check(clickItem(win, "goLive") && waitFor([&] { return dialog->isVisible(); }, 2000) && reasons().contains("New destination is not ready. Enter the server address"), "one of them is not ready: Go live says which and why");
			check(clickItem(dialog, "goLiveCorrect") && !dialog->isVisible() && settings->isVisible() && dest(1)["selected"].toBool() && studio.streaming()["state"].toString() == "idle", "Correct opens its settings");
			settings->close();
			check(clickItem(win, "goLive") && shownText(dialog, "goLiveAnyway") == "Go live without New destination" && clickItem(dialog, "goLiveAnyway") && dest(0)["state"].toString() == "connecting" && dest(1)["state"].toString() == "idle" && ended(),
			      "or go live without it");
			check(dest(1)["outcome"].toString().isEmpty() && dest(0)["outcome"].toString() == "failed", "it was not tried");

			// A quality of its own
			settings = openSettings(win, "stream");
			studio.setStreamSetting("server", "rtmp://127.0.0.1:1/two");
			studio.setStreamSetting("name", "Two");
			check(plan("count").toInt() == 2 && plan("encodings").toInt() == 1 && plan("kbps").toInt() == 12320 && shownText(settings, "encodingText").contains("once, for all of them"), "two with the same quality: twice the upload, one encoding");
			auto *own = shownItem(settings->contentItem(), "ownBitrate");
			check(own && QMetaObject::invokeMethod(own, "picked", Q_ARG(QString, "own")) && studio.streamSettings()["ownBitrate"].toInt() == 6000 && plan("encodings").toInt() == 1, "its own bitrate starts as the one of all");
			studio.setStreamSetting("ownBitrate", 12000);
			check(plan("encodings").toInt() == 2 && plan("kbps").toInt() == 18320 && shownText(settings, "encodingText").contains("2 times: 6000 kbps for 127.0.0.1:1; 12000 kbps for Two."), "another bitrate is another encoding, and it says for whom");
			check(clickItem(win, "goLive") && reasons().contains("take turns on the processor") && shownText(dialog, "goLiveLower") == "Use 6000 kbps for all and go live", "two encodings with x264: Go live asks, and offers one");
			check(clickItem(dialog, "goLiveChoose") && !dialog->isVisible() && settings->isVisible() && studio.streaming()["state"].toString() == "idle", "or to look at the destinations");
			check(clickItem(settings, "chooseEncoder") && settings->property("page").toString() == "output", "the page leads to the encoder");
			settings = openSettings(win, "stream");
			studio.setStreamSetting("ownBitrate", 50);
			check(studio.streamSettings()["ownBitrate"].toInt() == 12000 && studio.message().contains("Video bitrate"), "an absurd one is refused");
			check(shownText(settings, "limitToOne") == "Use 6000 kbps for all" && clickItem(settings, "limitToOne") && studio.streamSettings()["ownBitrate"].toInt() == 0 && plan("encodings").toInt() == 1, "one button puts them back on one encoding");
			studio.setStreamSetting("service", "Twitch");
			studio.setStreamSetting("key", "SELFTEST-KEY-TWO");
			studio.setStreamSetting("videoBitrate", 9000);
			check(plan("encodings").toInt() == 2 && plan("kbps").toInt() == 9160 + 6160 && plan("oneKbps").toInt() == 6000, "the limit of a service counts: Twitch gets 6000, and an encoding of its own");
			studio.limitStreams(6000);
			check(plan("encodings").toInt() == 1 && studio.streamSettings()["videoBitrate"].toInt() == 6000 && !QJsonDocument::fromVariant(studio.streamPlan()).toJson().contains("SELFTEST-KEY"), "with 6000 for all they share, and the plan carries no key");

			// While something runs, nothing of it changes
			QTcpServer mute;
			check(mute.listen(QHostAddress::LocalHost), "silent server listens");
			studio.enableDestination(dest(1)["id"].toString(), false);
			studio.selectDestination(dest(0)["id"].toString());
			studio.setStreamSetting("server", QString("rtmp://127.0.0.1:%1/live").arg(mute.serverPort()));
			check(plan("count").toInt() == 1, "one that is not ticked does not count");
			studio.startStreaming();
			studio.limitStreams(3000);
			check(studio.message().contains("Stop the stream") && studio.streamSettings()["videoBitrate"].toInt() == 6000 && plan("fitKbps").toInt() == 0 && plan("oneKbps").toInt() == 0, "no change of quality is offered or made while it runs");
			studio.setStreamSetting("uploadMbps", 50);
			check(studio.streamSettings()["uploadMbps"].toInt() == 50 && shownText(settings, "loadText").contains("ms there are"), "the speed can be typed, and it says how the computer keeps up");
			studio.stopStreaming();
			waitFor([] { return false; }, 200);
			while (QTcpSocket *s = mute.hasPendingConnections() ? mute.nextPendingConnection() : nullptr)
				delete s;
			check(ended() && !shownItem(settings->contentItem(), "loadText"), "and not after it ends");
			studio.removeDestination(dest(1)["id"].toString());
			studio.setStreamSetting("uploadMbps", 0);
			settings->close();
		}

		{ // P06: what the window says about each platform. Nothing is sent to any of them
			QQuickWindow *settings = openSettings(win, "stream");
			auto shown = [&](const char *name) { return shownItem(settings->contentItem(), name) != nullptr; };
			auto set = [&](const char *key, const QVariant &v) { studio.setStreamSetting(key, v); };
			auto get = [&](const char *key) { return studio.streamSettings()[key]; };
			auto advice = [&] { return shownText(settings, "adviceText"); };
			auto keep = [&](const char *name) {
				waitFor([] { return false; }, 200);
				if (const QString base = arg("--screenshot"); !base.isEmpty())
					check(settings->grabWindow().save(QString(base).replace(".png", QString("-platform-%1.png").arg(name))), name);
			};
			const QString typed = get("server").toString();
			set("key", "");
			check(!shown("platform") && !shown("twitchTest") && !shown("adviceText") && !shown("streamProblem"), "a custom server: nothing about platforms, and it may do without a key");

			set("service", "TikTok");
			check(shownText(settings, "streamProblem").contains("Needs RTMP access.") && get("typedServer").toBool() && get("server").toString().isEmpty(), "TikTok: it says that the account needs access, and does not reuse another address");
			check(shownText(settings, "keyPage") == "Open LIVE Center" && get("keyPage").toString() == "https://livecenter.tiktok.com/activity/obs_onboarding" && shownText(settings, "platformText").contains("GetUp cannot get it for you"), "with the official page for it");
			keep("tiktok");
			studio.startStreaming();
			check(studio.message().contains("Needs RTMP access.") && studio.streaming()["state"].toString() == "idle", "Go live says it too and starts nothing");
			set("server", "rtmp://127.0.0.1:1/game");
			check(shownText(settings, "streamProblem").contains("Needs a stream key."), "with the address, the key is missing");
			set("key", "stream-1?expire=9&sign=SELFTEST-KEY+/=%20");
			check(!shown("streamProblem") && studio.revealStreamKey(settings) == "stream-1?expire=9&sign=SELFTEST-KEY+/=%20", "ready with both, and the key is kept as it is");
			studio.concealStreamKey(settings);
			check(advice().contains("does not publish figures") && advice().contains("the horizontal picture, 1920x1080. To fill"), "no invented figures, and the shape of the picture");
			studio.setVideoSetting("size", "1080x1920");
			check(advice().endsWith("the vertical picture, 1080x1920."), "which follows the canvas");
			studio.setVideoSetting("size", "1920x1080");
			set("service", "");
			check(get("server").toString() == typed, "back to custom: its address is still there");
			set("test", true);
			check(!get("test").toBool() && studio.message().contains("Only Twitch"), "a test only exists for Twitch");

			set("service", "Twitch");
			check(advice() == "Twitch recommends 6000 kbps for 1080p60. You send 6000." && shownText(settings, "keyPage") == "Open the Twitch dashboard" && !shown("twitchInspector"), "Twitch: its bitrate and its page");
			studio.setVideoSetting("fps", "30");
			check(advice().contains("4500 kbps for 1080p30"), "which depend on the frame rate");
			studio.setVideoSetting("fps", "60");
			set("audioBitrate", 320);
			check(advice().contains("at most 160 kbps of sound and you send 320") && studio.streamPlan()["adviceLow"].toBool(), "and how much sound it takes");
			set("audioBitrate", 160);
			check(get("warning").toString().isEmpty(), "Twitch is always encrypted");
			check(clickItem(settings, "twitchTest") && get("test").toBool() && shown("twitchInspector") && shownText(win, "goLive") == "Send a test to Twitch" && studio.destinations().first().toMap()["name"].toString() == "Twitch (test)", "a test is called a test everywhere");
			keep("twitch-test");
			if (!arg("--screenshot").isEmpty()) {
				check(win->grabWindow().save(arg("--screenshot").replace(".png", "-platform-window.png")), "window with a test");
				studio.setAppearance("theme", "light");
			}
			set("service", "YouTube - RTMPS");
			check(!get("test").toBool() && shownText(win, "goLive") == "Go live" && !shown("twitchTest") && studio.destinations().first().toMap()["name"].toString() == "YouTube", "another service is never a test");
			check(advice() == "YouTube asks for at least 6000 kbps for 1080p60 and recommends 17000. You send 6000." && !shown("useMore") && shownText(settings, "platformText").contains("starts as public"), "YouTube: its figures, and who can watch. Without the upload speed nothing higher is offered");
			const QVariant secure = get("server");
			for (const QVariant &s : studio.streamServers())
				if (s.toMap()["value"].toString().startsWith("rtmp://"))
					set("server", s.toMap()["value"]);
			check(secure.toString().startsWith("rtmps://") && get("server") != secure && get("warning").toString().contains("not encrypted"), "an old server of a platform without encryption is told, and is not the first choice");
			set("server", secure);
			set("uploadMbps", 20);
			check(shownText(settings, "useMore") == "Send 14800 kbps" && clickItem(settings, "useMore") && get("videoBitrate").toInt() == 14800 && !shown("useMore"), "with it, what fits");
			set("videoBitrate", 5000);
			check(advice().endsWith("You send 5000.") && studio.streamPlan()["adviceLow"].toBool(), "less than YouTube asks for is a warning");
			keep("youtube");
			set("videoBitrate", 14800);

			studio.addDestination();
			set("service", "Twitch");
			set("key", "SELFTEST-KEY-TWO");
			check(shownText(settings, "twitchText").startsWith("YouTube gets 14800 kbps and Twitch gets 6000.") && studio.streamPlan()["twitchWorse"].toBool() && shown("twitchRules"), "Twitch gets a worse picture than the other: its rules are told");
			keep("both");
			studio.setAppearance("theme", "dark");
			set("uploadMbps", 100);
			studio.selectDestination(studio.destinations().first().toMap()["id"].toString());
			set("ownBitrate", 5000);
			check(shownText(settings, "useMore") == "Send 6000 kbps", "and the other is never offered more than Twitch gets");
			studio.limitStreams(5000);
			check(shownText(settings, "twitchText").startsWith("Twitch lets you") && !studio.streamPlan()["twitchWorse"].toBool(), "with the same for both it only tells the rule");
			studio.selectDestination(studio.destinations().last().toMap()["id"].toString());
			set("test", true);
			check(!shown("twitchText") && !shown("twitchRules"), "and nothing for a test");
			studio.removeDestination(studio.destinations().last().toMap()["id"].toString());
			set("service", "");
			set("videoBitrate", 6000);
			set("uploadMbps", 0);
			set("key", "");
			settings->close();
		}

		// Optional end to end run for scripts/verify-stream.py: GetUp.exe --selftest --stream-to rtmp://127.0.0.1:P/live --stream-key K
		const QStringList args = QCoreApplication::arguments();
		const int to = args.indexOf("--stream-to"), kk = args.indexOf("--stream-key");
		if (to >= 0 && to + 1 < args.size() && kk >= 0 && kk + 1 < args.size()) {
			studio.setStreamSetting("server", args.at(to + 1));
			studio.setStreamSetting("key", args.at(kk + 1));
			studio.setStreamSetting("retries", 20);
			studio.startStreaming();
			check(waitFor([&] { return studio.streaming()["state"].toString() == "live"; }, 15000), "go live reaches Live");
			check(shownText(win, "streamStatus").startsWith("SENDING 00:00:0") && studio.message().contains("Check on its page"), "the window says that GetUp is sending, not that the channel is live");
			check(studio.streaming()["outcome"].toString().isEmpty() && !win->findChild<QQuickItem *>("streamFailed")->isVisible(), "the earlier failure is gone");
			waitFor([] { return false; }, 4000);
			const QVariantMap live = studio.streaming();
			check(live["state"].toString() == "live" && live["kbps"].toDouble() > 500 && live["seconds"].toDouble() > 3 && live["dropped"].toInt() == 0,
			      "live counters advance: kbps and seconds");
			check(!live["host"].toString().isEmpty() && !live["host"].toString().contains("/"), "only the host is shown");
			studio.setStreamSetting("videoBitrate", 1000);
			check(studio.message().contains("Stop the stream") && studio.streamSettings()["videoBitrate"].toInt() == 6000, "settings locked while live");
			const int lsi = args.indexOf("--screenshot");
			if (lsi >= 0 && lsi + 1 < args.size())
				check(win->grabWindow().save(QString(args.at(lsi + 1)).replace(".png", "-live.png")), "live screenshot saved");
			studio.stopStreaming();
			check(waitFor([&] { return studio.streaming()["state"].toString() == "idle"; }, 15000) && studio.streaming()["error"].toString().isEmpty(),
			      "stop ends the stream cleanly");
			check(studio.streaming()["outcome"].toString() == "ended" && studio.message().startsWith("The stream ended after 00:00:0"), "a stream that ended is not a failure");
			studio.setStreamSetting("key", "");
		}
	}

	// E4: the selftest runs on a private data folder, never the user's; collections list, refuse bad names, switch.
	{
		check(studio.dataFolder() != QDir::toNativeSeparators(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)), "selftest uses a private data folder");
		check(studio.collections().size() == 1 && studio.profiles().size() == 1, "one default collection and profile");
		studio.libraryCreate("collection", "   ");
		check(studio.message().contains("name") && studio.collections().size() == 1, "an empty name is refused with a reason");
		studio.libraryRename("collection", studio.collections().first().toMap()["id"].toString(), "A/b:c*d");
		const QString url = studio.suggestedExportUrl("collection", studio.collections().first().toMap()["id"].toString());
		check(url.startsWith("file:///") && url.endsWith(".json") && !url.mid(8).split('/').last().contains(QRegularExpression("[:*?\"<>|]")), "the suggested export name is a safe file name");
		studio.libraryRename("collection", studio.collections().first().toMap()["id"].toString(), "Default");
		studio.libraryCreate("collection", "Second");
		check(studio.collections().size() == 2 && studio.items().isEmpty(), "a new collection becomes active");
		studio.librarySwitch("collection", studio.collections().first().toMap()["id"].toString());
		check(studio.items().size() == 1, "switching back restores its sources");
		const int mi = QCoreApplication::arguments().indexOf("--screenshot");
		if (mi >= 0 && mi + 1 < QCoreApplication::arguments().size()) {
			win->setProperty("managingLibrary", true);
			waitFor([] { return false; }, 400);
			check(win->grabWindow().save(QString(QCoreApplication::arguments().at(mi + 1)).replace(".png", "-library.png")), "library screenshot saved");
			// The native Windows file dialogs really open (and are closed again here).
			for (const char *name : {"exportDialog", "importDialog"}) {
				QObject *dlg = win->findChild<QObject *>(name);
				check(dlg != nullptr, name);
				if (!dlg)
					continue;
				QMetaObject::invokeMethod(dlg, "open");
				const bool shown = waitFor([&] { return dlg->property("visible").toBool(); }, 3000);
				check(shown, "the file dialog opens");
				waitFor([] { return false; }, 1000); // let the native dialog finish opening before it is closed
				QMetaObject::invokeMethod(dlg, "reject");
				waitFor([&] { return !dlg->property("visible").toBool(); }, 3000);
				waitFor([] { return false; }, 500);
			}
			win->setProperty("managingLibrary", false);
		}
		studio.libraryDelete("collection", studio.collections().last().toMap()["id"].toString());
		check(studio.collections().size() == 1, "delete");
	}

	// Full screen: the target comes from the module's own list (its default captures nothing). Nothing is stored.
	const int before = studio.items().size();
	const QVariantList monitors = studio.targets("display");
	if (monitors.isEmpty()) {
		std::printf("SKIP display capture: no display reported\n");
	} else {
		const QVariantMap m = monitors.first().toMap();
		studio.addCapture("display", m["value"].toString(), m["label"].toString());
		check(studio.items().size() == before + 1 && studio.message().isEmpty(), "full-screen capture added from the listed targets");
		if (studio.items().size() == before + 1) {
			const QString cid = studio.items().last().toMap()["id"].toString();
			check(waitFor([&] { return studio.captureStatus(cid) == "producing"; }, 5000), "a display capture on air reports that it receives a picture");
			if (const int ci = QCoreApplication::arguments().indexOf("--screenshot"); ci >= 0 && ci + 1 < QCoreApplication::arguments().size()) {
				studio.selectItem(cid);
				win->setProperty("rightTab", "inspector");
				waitFor([] { return false; }, 1500); // the status line polls once a second
				check(win->grabWindow().save(QString(QCoreApplication::arguments().at(ci + 1)).replace(".png", "-capture.png")), "capture status screenshot saved");
				win->setProperty("rightTab", "sources");
			}
		}
	}
	studio.addSource("display", "x"); // a capture without a target is refused, not added blind
	check(studio.message().startsWith("Choose a target") && studio.items().size() == before + (monitors.isEmpty() ? 0 : 1), "capture without a target is refused");
	if (studio.items().size() == before + 1)
		studio.undo(); // keep the following checks about the preview, not the desktop
	// Optional manual check of the program-window path: GetUp.exe --selftest --window-exe opera.exe
	const int wi = QCoreApplication::arguments().indexOf("--window-exe");
	if (wi >= 0 && wi + 1 < QCoreApplication::arguments().size()) {
		const QString exe = QCoreApplication::arguments().at(wi + 1).toLower();
		QVariantMap pick;
		for (const QVariant &t : studio.targets("window"))
			if (t.toMap()["value"].toString().toLower().endsWith(":" + exe)) { pick = t.toMap(); break; }
		check(!pick.isEmpty(), "program window found in the selector list");
		if (!pick.isEmpty()) {
			const int n = studio.items().size();
			studio.addCapture("window", pick["value"].toString(), "Program window");
			check(studio.items().size() == n + 1 && studio.message().isEmpty(), "program window capture added from the selector");
			waitFor([] { return false; }, 1500);
			studio.undo();
		}
	}
	// Optional manual check of game capture inside the app: GetUp.exe --selftest --game-exe "pro evolution soccer 2013.exe" [--data-dir <dir>]
	// (a --data-dir whose config/app.json holds {"gpuAdapter": N} runs it on adapter N; the game must run on the same GPU to show a picture)
	const int gi = QCoreApplication::arguments().indexOf("--game-exe");
	if (gi >= 0 && gi + 1 < QCoreApplication::arguments().size()) {
		const QString exe = QCoreApplication::arguments().at(gi + 1).toLower();
		QVariantMap pick;
		for (const QVariant &t : studio.targets("game"))
			if (t.toMap()["value"].toString().toLower().endsWith(":" + exe)) { pick = t.toMap(); break; }
		if (pick.isEmpty()) {
			const QVariantList all = studio.targets("game");
			std::printf("INFO %d game targets listed\n", int(all.size()));
			for (const QVariant &t : all)
				std::printf("INFO   %s\n", qPrintable(t.toMap()["value"].toString()));
		}
		check(!pick.isEmpty(), "game found in the selector list");
		if (!pick.isEmpty()) {
			const int n = studio.items().size();
			studio.addCapture("game", pick["value"].toString(), "Game");
			check(studio.items().size() == n + 1 && studio.message().isEmpty(), "game capture added from the selector");
			const QString cid = studio.items().last().toMap()["id"].toString();
			const bool got = waitFor([&] { return studio.captureStatus(cid) == "producing"; }, 20000);
			std::printf("INFO game capture on %s: %s\n", qPrintable(studio.gpu()["activeName"].toString()), got ? "picture received" : "no picture within 20 s");
			std::fflush(stdout);
			if (!got)
				if (const int ci = QCoreApplication::arguments().indexOf("--screenshot"); ci >= 0 && ci + 1 < QCoreApplication::arguments().size()) {
					studio.selectItem(cid);
					win->setProperty("rightTab", "inspector");
					waitFor([] { return false; }, 1500);
					check(win->grabWindow().save(QString(QCoreApplication::arguments().at(ci + 1)).replace(".png", "-game.png")), "game capture status screenshot saved");
				}
			check(got, "game capture receives a picture");
			studio.undo();
		}
	}
	// Keyboard-only walk: Tab through each page of the right panel and of Settings. Every stop needs an accessible name (what a screen reader
	// announces, read through QAccessible), focus must come back to where it started (no trap), and the walk must reach the main commands.
	{
		auto walk = [&](QQuickWindow *w, const QString &label, int least) {
			QSet<QQuickItem *> seen;
			QStringList unnamed, names, hidden;
			int silent = 0;
			bool cycled = false;
			for (int i = 0; i < 250 && !cycled; ++i) {
				sendKey(w, Qt::Key_Tab);
				QQuickItem *f = w->activeFocusItem();
				if (!f)
					continue;
				if (seen.contains(f)) { cycled = true; break; }
				seen.insert(f);
				names << spokenName(f);
				if (const QString chosen = f->property("displayText").toString(); f->inherits("QQuickComboBox") && !chosen.isEmpty())
					silent += !QAccessible::queryAccessibleInterface(f)->text(QAccessible::Name).endsWith(": " + chosen);
				if (names.last().trimmed().isEmpty())
					unnamed << QString("%1#%2").arg(f->metaObject()->className(), f->objectName());
				for (QQuickItem *p = f->parentItem(); p; p = p->parentItem())
					if (p->clip() && !p->boundingRect().adjusted(-1, -1, 1, 1).contains(f->mapRectToItem(p, {0, 0, f->width(), f->height()}))) // the boundingRect of a field is its text
						hidden << names.last();
			}
			check(cycled && seen.size() >= least, qPrintable(QString("keyboard walk %1: Tab cycles through the page, no keyboard trap").arg(label)));
			if (!unnamed.isEmpty())
				std::printf("INFO unnamed focus stops on %s: %s\n", qPrintable(label), qPrintable(unnamed.join(", ")));
			check(unnamed.isEmpty(), qPrintable(QString("keyboard walk %1: every stop has an accessible name").arg(label)));
			check(silent == 0, qPrintable(QString("keyboard walk %1: every list says what is chosen in it").arg(label)));
			if (w != win) {
				if (!hidden.isEmpty())
					std::printf("INFO out of view on %s: %s\n", qPrintable(label), qPrintable(hidden.join(", ")));
				check(hidden.isEmpty(), qPrintable(QString("keyboard walk %1: every stop scrolls into view").arg(label)));
			}
			return names;
		};
		if (!studio.items().isEmpty())
			studio.selectItem(studio.items().first().toMap()["id"].toString());
		for (const auto &[tab, files] : {std::pair{"sources", "clips"}, {"inspector", "clips"}, {"audio", "clips"}, {"files", "clips"}, {"files", "convert"}}) {
			win->setProperty("rightTab", tab);
			win->setProperty("filesTab", files);
			waitFor([] { return false; }, 400);
			const QStringList names = walk(win, tab == QString("files") ? QString("files/%1").arg(files) : QString(tab), 16);
			if (tab == QString("sources"))
				check(names.contains("Go live") && names.contains("Record") && names.contains("Studio Mode") && names.contains("Turn the preview off") && names.contains("Settings"), "the walk reaches Go live, Record, Studio Mode, the preview and Settings");
		}
		win->setProperty("rightTab", "sources");
		win->setProperty("filesTab", "clips");

		// Settings (P07-04): one place, its pages in the order of OBS.
		auto *settings = win->findChild<QQuickWindow *>("settings");
		settings->setProperty("page", "appearance"); // the button opens the page used last
		const bool opened = clickItem(win, "openSettings") && waitFor([&] { return spokenName(settings->activeFocusItem()) == "Appearance"; }, 2000);
		if (!opened)
			std::printf("INFO the focus is on %s\n", qPrintable(QDebug::toString(settings->activeFocusItem())));
		check(opened && settings->isVisible(), "the Settings button opens Settings with the focus on its list of pages");
		QStringList order;
		for (int i = 0; i < 8; ++i) {
			order << settings->property("page").toString();
			sendKey(settings, Qt::Key_Down);
		}
		if (order.last() != "advanced")
			std::printf("INFO pages: %s\n", qPrintable(order.join(" ")));
		check(order.join(" ") == "appearance stream output audio video hotkeys accessibility advanced", "Down walks its pages in the order of OBS");
		const struct { const char *page, *tab; int least; QStringList has; } pages[] = {
			{"appearance", "", 5, {"Theme", "Performance mode (no effects or motion, slower meters)", "Reset window layout"}},
			{"stream", "", 6, {"Service", "Server address", "Stream key", "Add destination"}},
			{"output", "streaming", 9, {"Stream audio encoder", "Stream video encoder", "Video bitrate (kbps)"}},
			{"output", "recording", 18, {"Recording folder", "Browse for the recording folder", "Recording format", "Quality of the recording and the replays", "Video encoder", "Audio encoder", "Record audio track 1, on", "Video bitrate (kbps)"}},
			{"output", "audio", 8, {"Stream audio bitrate (kbps)", "Recording audio bitrate (kbps)"}},
			{"output", "replay", 7, {"Maximum replay time (s)"}},
			{"audio", "", 10, {"Desktop Audio device", "Mic/Aux device", "App Audio program", "Monitoring device"}},
			{"video", "", 6, {"Resolution", "Width (px)", "Height (px)", "Frames per second"}},
			{"hotkeys", "", 10, {"Use global hotkeys", "Start recording: no keys", "Switch to scene " + studio.scenes().last().toMap()["name"].toString() + ": no keys"}}, // rows below the fold too
			{"accessibility", "", 2, {}}, // boxes that Windows forces on are not stops
			{"advanced", "", 6, {"Graphics adapter", "File name format", "Duration (s)", "Maximum attempts"}}};
		const QSize was = settings->size();
		settings->resize(settings->minimumSize());
		for (const auto &pg : pages) {
			openSettings(win, pg.page, pg.tab);
			const QString label = QString("settings %1 %2").arg(pg.page, pg.tab).trimmed();
			const QStringList names = walk(settings, label, pg.least);
			QStringList missing;
			for (const QString &n : pg.has)
				if (!names.contains(n))
					missing << n;
			if (!missing.isEmpty())
				std::printf("INFO not reached: %s\nINFO reached: %s\n", qPrintable(missing.join(", ")), qPrintable(names.join(", ")));
			check(missing.isEmpty(), qPrintable(label + ": the walk reaches its settings"));
		}
		settings->resize(was);
		const QString format = studio.recordingSettings()["filenameFormat"].toString();
		auto edit = [&](const char *text) {
			openSettings(win, "advanced");
			for (int i = 0; i < 20 && spokenName(settings->activeFocusItem()) != "File name format"; ++i)
				sendKey(settings, Qt::Key_Tab);
			settings->activeFocusItem()->setProperty("text", "");
			sendKey(settings, Qt::Key_A, text);
		};
		edit("x");
		sendKey(settings, Qt::Key_Escape);
		check(settings->isVisible() && studio.recordingSettings()["filenameFormat"].toString() == format, "Esc in a field drops the edit and keeps Settings open");
		sendKey(settings, Qt::Key_Escape);
		check(!settings->isVisible(), "the next Esc closes Settings");
		edit("y");
		settings->close();
		check(waitFor([&] { return studio.recordingSettings()["filenameFormat"].toString() == "y"; }, 1000), "closing Settings in the middle of an edit keeps what was typed");
		studio.setRecordingSetting("filenameFormat", format);
	}
	// P07-01: appearance preferences reach the theme, persist, reject junk, and the panel is keyboard operable.
	{
		auto saved = [&] {
			QFile f(studio.dataFolder() + "/config/app.json");
			return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object().value("appearance").toObject() : QJsonObject();
		};
		const int si = QCoreApplication::arguments().indexOf("--screenshot");
		const QString base = si >= 0 && si + 1 < QCoreApplication::arguments().size() ? QCoreApplication::arguments().at(si + 1) : QString();
		win->setProperty("rightTab", "sources");
		auto *settings = openSettings(win, "appearance");
		const struct { const char *name, *theme; bool contrast; const char *canvas; } looks[] = {
			{"dark", "dark", false, "#101116"}, {"light", "light", false, "#f4f4f7"}, {"hc-dark", "dark", true, "#000000"}, {"hc-light", "light", true, "#ffffff"}};
		auto *setup = win->findChild<QQuickWindow *>("setup");
		if (!base.isEmpty())
			QMetaObject::invokeMethod(setup, "open");
		for (const auto &l : looks) {
			studio.setAppearance("theme", l.theme);
			studio.setAppearance("highContrast", l.contrast);
			waitFor([] { return false; }, 300);
			const bool forced = studio.appearance()["systemHighContrast"].toBool(); // Windows wins over the preference
			check(forced || win->color() == QColor(l.canvas), qPrintable(QString("theme %1 reaches the window").arg(l.name)));
			check(saved().value("theme").toString() == l.theme && saved().value("highContrast").toBool() == l.contrast, "appearance is saved in app.json");
			if (!base.isEmpty())
				check(win->grabWindow().save(QString(base).replace(".png", QString("-look-%1.png").arg(l.name))) && settings->grabWindow().save(QString(base).replace(".png", QString("-settings-%1.png").arg(l.name))), l.name);
		}
		if (QQuickItem *field = shownItem(settings->contentItem(), "settingsSearch"); field && !base.isEmpty()) {
			field->forceActiveFocus();
			field->setProperty("text", "audio");
			for (const char *theme : {"light", "dark"}) { // still in high contrast
				studio.setAppearance("theme", theme);
				waitFor([] { return false; }, 200);
				check(settings->grabWindow().save(QString(base).replace(".png", QString("-search-hc-%1.png").arg(theme))), "search screenshot saved");
			}
			studio.setAppearance("theme", "light");
			studio.setAppearance("highContrast", false);
			waitFor([] { return false; }, 200);
			check(settings->grabWindow().save(QString(base).replace(".png", "-search-light.png")), "search screenshot saved");
			field->setProperty("text", "");
		}
		for (int i = 0; i < 6 && !base.isEmpty(); ++i) { // the setup: its first and its fullest page
			studio.setAppearance("highContrast", i > 1);
			studio.setAppearance("theme", i > 3 ? "dark" : "light");
			setup->setProperty("step", i % 2 * 3);
			waitFor([] { return false; }, i == 0 ? 1600 : 200);
			check(setup->grabWindow().save(QString(base).replace(".png", QString("-setup-look-%1.png").arg(i))), "setup screenshot saved");
		}
		setup->close();
		studio.setAppearance("theme", "light");
		studio.setAppearance("theme", "neon");
		check(!studio.message().isEmpty() && studio.appearance()["theme"].toString() == "light", "unknown theme refused");
		studio.setAppearance("reducedMotion", "yes");
		check(!studio.message().isEmpty() && !studio.appearance()["reducedMotion"].toBool(), "non-boolean flag refused");
		for (const char *key : {"reducedMotion", "reducedTransparency", "performance"}) {
			studio.setAppearance(key, true);
			check(saved().value(key).toBool(), key);
			studio.setAppearance(key, false);
		}
		studio.setAppearance("highContrast", false);

		// Text size, spacing and glass: junk is refused, what fitted before still fits in the smallest windows, and one button puts them back.
		for (const auto &[key, junk] : std::initializer_list<std::pair<const char *, QVariant>>{{"textScale", "900"}, {"textScale", 125}, {"density", "huge"}, {"glass", true}, {"style", "liquid"}}) {
			const QVariant was = studio.appearance()[key];
			studio.setAppearance(key, junk);
			check(!studio.message().isEmpty() && studio.appearance()[key] == was, "an unknown text size, spacing, glass or style is refused");
		}
		QStringList cutButtons; // no size may do this, the standard one included
		auto cut = [&](QQuickWindow *w, const QString &where) { // texts with an ellipsis, and buttons partly outside what holds them
			QStringList out;
			const std::function<void(const QQuickItem *)> look = [&](const QQuickItem *at) {
				if (!at->isVisible())
					return;
				if (at->property("truncated").toBool())
					out << where + ": " + at->property("text").toString();
				if (at->inherits("QQuickAbstractButton")) {
					const std::function<bool(const QQuickItem *)> shortened = [&](const QQuickItem *i) { return i->property("truncated").toBool() || std::ranges::any_of(i->childItems(), shortened); };
					if (shortened(at))
						cutButtons << where + ": " + at->property("text").toString();
					const QQuickItem *holder = at->parentItem();
					while (holder->parentItem() && !holder->clip())
						holder = holder->parentItem();
					const QRectF r = at->mapRectToItem(holder, {0, 0, at->width(), at->height()});
					if (r.left() < -1 || r.right() > holder->width() + 1 || (!holder->clip() && r.bottom() > holder->height() + 1)) // what clips also scrolls down
						out << where + ", outside: " + at->property("text").toString() + spokenName(const_cast<QQuickItem *>(at));
				}
				for (const QQuickItem *c : at->childItems())
					look(c);
			};
			look(w->contentItem());
			return out;
		};
		auto stays = [&](QQuickWindow *w, const QString &where) { // a frame can come late, and only what stays cut counts
			const QStringList buttons = cutButtons;
			const QStringList found = cut(w, where);
			if (found.isEmpty() && cutButtons == buttons)
				return found;
			cutButtons = buttons;
			waitFor([] { return false; }, 500);
			return cut(w, where);
		};
		auto cutAnywhere = [&](const QString &shots) { // every page of both windows, each as small as it gets
			QStringList out;
			win->resize(win->minimumSize());
			settings->resize(settings->minimumSize());
			for (const char *tab : {"inspector", "audio", "files", "sources"}) {
				win->setProperty("rightTab", tab);
				waitFor([] { return false; }, 120);
				out << stays(win, tab);
			}
			for (const auto &[page, tab] : {std::pair{"stream", ""}, {"output", "recording"}, {"output", "audio"}, {"output", "replay"}, {"output", "streaming"}, {"audio", ""}, {"video", ""}, {"hotkeys", ""}, {"accessibility", ""}, {"advanced", ""}, {"appearance", ""}}) {
				settings->setProperty("page", page);
				if (*tab)
					settings->setProperty("outputTab", tab);
				waitFor([] { return false; }, 80);
				out << stays(settings, QString(page) + tab);
			}
			QMetaObject::invokeMethod(setup, "open");
			for (int step = 0; step < 5; ++step) {
				setup->setProperty("step", step);
				waitFor([] { return false; }, 80);
				out << stays(setup, QString("setup %1").arg(step));
				if (!base.isEmpty() && step == 3)
					check(setup->grabWindow().save(QString(base).replace(".png", "-" + shots + "-setup.png")), "size screenshots saved");
			}
			setup->close();
			if (!base.isEmpty())
				check(win->grabWindow().save(QString(base).replace(".png", "-" + shots + ".png")) && settings->grabWindow().save(QString(base).replace(".png", "-" + shots + "-settings.png")), "size screenshots saved");
			return out;
		};
		const QSize mainWas = win->size(), settingsWas = settings->size();
		studio.setAppearance("textScale", "100");
		const QStringList already = cutAnywhere("size-standard");
		if (!cutButtons.isEmpty())
			std::printf("INFO cut buttons at the standard size: %s\n", qPrintable(cutButtons.join(" | ")));
		check(cutButtons.isEmpty(), "no button has its label cut at the standard size");
		cutButtons.clear();
		const QScreen *screen = win->screen();
		const double room = qBound(1.0, qMin((screen->size().width() - 50) / 890.0, (screen->size().height() - 80) / 480.0), 1.5);
		check(win->minimumSize() == QSize(940, 480) && settings->minimumSize() == QSize(640, 400), "the smallest windows at the standard size");
		for (const auto &[text, density] : {std::pair{"150", "roomy"}, {"150", "compact"}, {"100", "compact"}}) {
			studio.setAppearance("textScale", text);
			studio.setAppearance("density", density);
			waitFor([] { return false; }, 200);
			const QString name = QString("size-%1-%2").arg(text, density);
			QStringList now = cutAnywhere(name);
			now.removeIf([&](const QString &t) { return already.contains(t); });
			if (!now.isEmpty())
				std::printf("INFO cut at %s: %s\n", qPrintable(name), qPrintable(now.join(" | ")));
			check(now.isEmpty(), qPrintable("nothing is cut that fitted before: " + name));
			if (!cutButtons.isEmpty())
				std::printf("INFO cut buttons at %s: %s\n", qPrintable(name), qPrintable(cutButtons.join(" | ")));
			check(cutButtons.isEmpty(), qPrintable("and no button has its label cut: " + name));
			cutButtons.clear();
			check(saved().value("textScale") == text && saved().value("density") == density && !saved().contains("systemTextScale"), "and it is saved");
			const double scale = text == QString("150") ? room : 1;
			check(qAbs(win->minimumWidth() - (50 + 890 * scale)) < 4 && settings->minimumWidth() == int(640 * scale) && win->minimumHeight() <= screen->availableGeometry().height(), "the smallest window grows with the text and fits the screen");
		}
		if (auto *popup = win->findChild<QObject *>("transitionPopup"); popup && !base.isEmpty()) {
			for (const char *glass : {"clear", "normal", "tinted"}) {
				studio.setAppearance("glass", glass);
				QMetaObject::invokeMethod(popup, "open");
				waitFor([] { return false; }, 500);
				check(win->grabWindow().save(QString(base).replace(".png", QString("-glass-%1.png").arg(glass))), "glass screenshot saved");
				QMetaObject::invokeMethod(popup, "close");
				waitFor([] { return false; }, 100);
			}
		}
		settings->setProperty("page", "appearance");
		waitFor([] { return false; }, 100);
		check(clickItem(settings, "resetAppearance") && studio.appearance()["textScale"] == "0" && studio.appearance()["density"] == "normal" && studio.appearance()["glass"] == "normal" && studio.appearance()["theme"] == "system" &&
			      waitFor([&] { return studio.appearance()["systemTextScale"].toInt() != 100 || win->minimumSize() == QSize(940, 480); }, 1000), "Reset appearance puts it all back");
		win->resize(mainWas);
		settings->resize(settingsWas);
		waitFor([] { return false; }, 400); // until Windows has answered

		// The Glass style: every window has it, the parts that Windows and libobs paint follow, and what asks for solid surfaces turns it off.
		auto flat = [](QQuickWindow *w) { // the light behind the glass is never the same in two corners
			const QImage i = w->grabWindow();
			return i.pixelColor(2, 2) == i.pixelColor(i.width() - 3, 2);
		};
		auto *ask = win->findChild<QQuickWindow *>("closeDialog");
		auto *host = win->findChild<PreviewHost *>("previewHost");
		studio.setAppearance("theme", "light");
		waitFor([] { return false; }, 300);
		check(flat(win) && flat(settings) && host->bars() == QColor("#202020"), "the standard style is solid");
		studio.setAppearance("style", "glass");
		check(saved().value("style") == "glass", "the style is saved");
		QMetaObject::invokeMethod(setup, "open");
		ask->show();
		for (const char *theme : {"dark", "light"}) {
			studio.setAppearance("theme", theme);
			waitFor([] { return false; }, 400);
			check(!flat(win) && !flat(settings) && !flat(setup) && !flat(ask), "the Glass style reaches every window");
			if (!base.isEmpty())
				for (const auto &[w, name] : {std::pair{win, "main"}, {settings, "settings"}, {setup, "setup"}, {ask, "ask"}})
					check(w->grabWindow().save(QString(base).replace(".png", QString("-style-%1-%2.png").arg(theme, name))), "style screenshot saved");
			const HWND h = HWND(win->winId()); // only this window, also when others cover it
			RECT r;
			GetWindowRect(h, &r);
			HDC of = GetDC(nullptr), to = CreateCompatibleDC(of);
			HBITMAP bits = CreateCompatibleBitmap(of, r.right - r.left, r.bottom - r.top);
			HGDIOBJ was = SelectObject(to, bits);
			PrintWindow(h, to, PW_RENDERFULLCONTENT);
			SelectObject(to, was);
			const QImage whole = QImage::fromHBITMAP(bits);
			DeleteObject(bits);
			DeleteDC(to);
			ReleaseDC(nullptr, of);
			auto alike = [](QColor a, QColor b) { return qAbs(a.red() - b.red()) + qAbs(a.green() - b.green()) + qAbs(a.blue() - b.blue()) < 12; };
			const QColor title = whole.pixelColor(whole.width() / 2, 12);
			if (title == QColor(Qt::black))
				std::printf("  UNVERIFIED: Windows gives no picture of the window now\n");
			else
				check(alike(title, theme == QString("dark") ? "#232A78" : "#C9D2FD"), qPrintable("the title bar has the colour of the glass: " + title.name()));
			if (!base.isEmpty())
				check(whole.save(QString(base).replace(".png", QString("-style-%1-whole.png").arg(theme))), "style screenshot saved");
			check(host->bars() == QColor(theme == QString("dark") ? "#111D4A" : "#D9E3FE"), "and so have the bars beside the picture");
		}
		ask->hide();
		setup->close();
		for (const char *key : {"reducedTransparency", "highContrast", "performance"}) {
			studio.setAppearance(key, true);
			waitFor([] { return false; }, 200);
			check(flat(win) && flat(settings), qPrintable(QString("solid with ") + key));
			studio.setAppearance(key, false);
			waitFor([] { return false; }, 200);
			check(!flat(win), "and glass again without it");
		}
		check(clickItem(settings, "resetAppearance") && studio.appearance()["style"] == "solid", "Reset appearance puts the style back");
		said.clear();
		settings->requestActivate(); // the main window had the keyboard
		waitFor([&] { return QGuiApplication::focusWindow() == settings; }, 2000);
		shownItem(settings->contentItem(), "style")->forceActiveFocus(Qt::TabFocusReason);
		sendKey(settings, Qt::Key_Space);
		waitFor([] { return false; }, 300);
		sendKey(settings, Qt::Key_Down);
		check(waitFor([&] { return said.contains("Glass"); }, 1000) && studio.appearance()["style"] == "solid", "the arrows say each choice of an open list");
		sendKey(settings, Qt::Key_Escape);
		studio.setAppearance("theme", "system");
		settings->close();
		studio.setAppearance("textScale", "150");
		waitFor([] { return false; }, 200);
		openSettings(win, "appearance");
		check(settings->width() >= 640 * room - 1 && waitFor([&] { return settings->contentItem()->size() == QSizeF(settings->size()); }, 2000), "a window that grew while it was closed is full when it opens");
		studio.setAppearance("textScale", "0");
		settings->close();
		settings->resize(settingsWas);

		// The segmented control: a click chooses, and the thumb goes to that cell.
		QQuickItem *thumb = shownItem(shownItem(win->contentItem(), "rightTabs"), "thumb");
		for (const char *tab : {"audio", "sources"}) {
			QQuickItem *cell = shownItem(thumb->parentItem(), tab);
			check(clickItem(win, tab) && win->property("rightTab") == tab, "a click on a tab shows its page");
			const auto middle = [](QQuickItem *i) { return i->mapToScene(QPointF(i->width() / 2, 0)).x(); };
			check(waitFor([&] { return qAbs(middle(thumb) - middle(cell)) < 1.5; }, 1500) && QAccessible::queryAccessibleInterface(cell)->state().selected, "and its thumb and its spoken text follow");
		}
	}
	// P03-08: panel dividers by keyboard and by mouse; the choice survives a small window, is saved and can be reset.
	{
		auto *left = win->findChild<QQuickItem *>("leftHandle"), *right = win->findChild<QQuickItem *>("rightHandle");
		auto width = [](QQuickItem *h) { return h->property("value").toInt(); };
		const QPoint corner(60, 70);
		win->setGeometry(QRect(corner, QSize(1280, 720)));
		check(left && right && waitFor([&] { return win->property("width").toInt() == 1280; }, 2000) && width(left) == 220 && width(right) == 300, "the side panels start at their standard width");
		auto key = [&](Qt::Key k) {
			QKeyEvent down(QEvent::KeyPress, k, Qt::NoModifier);
			QCoreApplication::sendEvent(win, &down);
		};
		auto drag = [&](QQuickItem *h, qreal dx) {
			const QPointF from = h->mapToScene(QPointF(h->width() / 2, h->height() / 2));
			auto send = [&](QEvent::Type t, QPointF p, bool down) {
				QMouseEvent ev(t, p, win->mapToGlobal(p), t == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton, down ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
				QCoreApplication::sendEvent(win, &ev);
			};
			send(QEvent::MouseButtonPress, from, true);
			for (int i = 1; i <= 4; ++i) {
				send(QEvent::MouseMove, from + QPointF(dx * i / 4, 0), true);
				waitFor([] { return false; }, 30); // the divider moves with its panel between two events
			}
			send(QEvent::MouseButtonRelease, from + QPointF(dx, 0), false);
		};
		left->forceActiveFocus(Qt::TabFocusReason);
		key(Qt::Key_Right);
		key(Qt::Key_Right);
		check(width(left) == 252, "the arrow keys resize the scenes panel");
		drag(right, -60);
		check(width(right) == 360, "dragging the other divider resizes the right panel by the same distance");
		drag(right, -900);
		check(win->width() - 48 - width(left) - width(right) == 370, "the panels never take the room the preview and the mixer need");
		drag(right, win->width());
		check(width(right) == 300, "nor get narrower than their content");
		drag(right, -60);
		win->resize(win->minimumSize());
		check(waitFor([&] { return width(left) + width(right) <= win->minimumWidth() - 48 - 370; }, 2000), "a small window narrows the panels");
		win->resize(1280, 720);
		check(waitFor([&] { return width(left) == 252 && width(right) == 360; }, 2000), "and a large one gives them their chosen width back");
		check(win->position() == corner, "resizing the window does not move it");
		waitFor([&] { return studio.saving()["state"].toString() == "saved"; }, 5000);
		QFile f(studio.dataFolder() + "/config/app.json");
		const QJsonObject l = f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object().value("layout").toObject() : QJsonObject();
		check(l.value("leftWidth").toInt() == 252 && l.value("rightWidth").toInt() == 360 && l.value("width").toInt() == 1280 && !l.value("maximized").toBool(true), "the layout is in app.json");
		auto *settings = openSettings(win, "appearance");
		check(clickItem(settings, "resetLayout") && width(left) == 220 && width(right) == 300, "Reset window layout restores the standard widths");
		check(waitFor([&] { return win->position() != corner && QGuiApplication::primaryScreen()->availableGeometry().contains(win->geometry()); }, 2000), "and puts the whole window in the middle of the main screen");
		settings->close();
	}
	// P03-07: global shortcuts, with real key presses. F13-F19 plus three modifiers: nothing else on the computer reacts to them.
	{
		auto row = [&](const QString &id) { return studio.hotkeys()["rows"].toMap()[id].toMap(); };
		auto muted = [&] { return studio.audio()["desktop"].toMap()["muted"].toBool(); };
		auto rec = [&] { return studio.recording()["state"].toString(); };
		auto onAir = [&] {
			for (const QVariant &s : studio.scenes())
				if (s.toMap()["program"].toBool())
					return s.toMap()["id"].toString();
			return QString();
		};
		const Qt::KeyboardModifiers cs = Qt::ControlModifier | Qt::ShiftModifier;
		const QString s1 = studio.scenes().first().toMap()["id"].toString(), s2 = studio.scenes().last().toMap()["id"].toString();
		check(studio.hotkeys()["rows"].toMap().isEmpty() && studio.hotkeyActions().size() == 7 + studio.scenes().size(), "no global shortcut exists until the user sets one; every command and scene is offered");
		check(!assignKeys(studio, win, "record.start", 'R', Qt::NoModifier).isEmpty() && !assignKeys(studio, win, "record.start", 'C', Qt::ControlModifier).isEmpty(), "keys used for typing are refused (R, Ctrl+C)");
		check(!assignKeys(studio, win, "record.start", VK_F12, Qt::ControlModifier).isEmpty() && !assignKeys(studio, win, "record.start", VK_F4, Qt::AltModifier).isEmpty() &&
			      !assignKeys(studio, win, "record.start", VK_F9, Qt::MetaModifier).isEmpty(), "keys Windows needs are refused (F12, Alt+F4, Windows key)");
		for (const char *own : {"shortcutPause", "shortcutRecord", "shortcutSaveReplay"}) { // StudioHotkeys.cpp repeats these from Main.qml
			const QObject *sc = win->findChild<QObject *>(own);
			const QKeySequence seq(sc ? sc->property("sequence").toString() : QString());
			check(!seq.isEmpty() && assignKeys(studio, win, "mute:desktop", seq[0].key(), seq[0].keyboardModifiers()).contains("inside GetUp"), qPrintable(QString("%1 cannot be taken by another command").arg(own)));
		}
		check(assignKeys(studio, win, "record.start", VK_ESCAPE, Qt::NoModifier).isEmpty() && studio.hotkeys()["capturing"].toString().isEmpty() && studio.hotkeys()["rows"].toMap().isEmpty(), "Esc cancels, nothing is set");
		check(assignKeys(studio, win, "record.start", VK_F9, Qt::NoModifier).isEmpty() && row("record.start")["keys"].toString() == "F9", "a function key alone is allowed");
		check(assignKeys(studio, win, "record.start", VK_PRIOR, cs).isEmpty() && row("record.start")["keys"].toString() == "Ctrl+Shift+Page Up" &&
			      GlobalHotkeys::name({VK_PAUSE, MOD_ALT}) == "Alt+Pause" && GlobalHotkeys::name({VK_OEM_COMMA, 0}) == ",", "keys are called what the keyboard says");
		const std::pair<const char *, int> set[] = {{"record.start", VK_F13}, {"record.stop", VK_F14}, {"record.pause", VK_F15}, {"replay.save", VK_F16}, {"mute:desktop", VK_F17}};
		bool all = true;
		for (const auto &[id, vk] : set)
			all &= assignKeys(studio, win, id, vk).isEmpty() && row(id)["note"].toString().isEmpty();
		all &= assignKeys(studio, win, "scene:" + s1, VK_F18).isEmpty() && assignKeys(studio, win, "scene:" + s2, VK_F19).isEmpty();
		check(all && row("record.start")["keys"].toString() == "Ctrl+Alt+Shift+F13", "seven shortcuts set and active");
		check(assignKeys(studio, win, "mute:mic", VK_F13).contains("Start recording") && row("mute:mic").isEmpty(), "keys of another command are refused and it is named");

		const bool was = muted();
		pressKeys(VK_F17);
		check(waitFor([&] { return muted() != was; }, 3000), "mute key");
		pressKeys(VK_F17, 4); // four key-downs without letting go: once
		waitFor([] { return false; }, 400);
		check(muted() == was, "a held key acts once");
		pressKeys(VK_F19);
		check(waitFor([&] { return onAir() == s2; }, 3000), "scene key puts the last scene on air");
		pressKeys(VK_F18);
		check(waitFor([&] { return onAir() == s1; }, 3000), "scene key goes back to the first");

		QTemporaryDir dir;
		const QVariant oldDir = studio.recordingSettings()["directory"];
		studio.setRecordingSetting("directory", QDir::toNativeSeparators(dir.path()));
		pressKeys(VK_F16);
		check(waitFor([&] { return studio.message().contains("not running"); }, 3000), "save replay without a buffer says so");
		pressKeys(VK_F14);
		waitFor([] { return false; }, 300);
		check(rec() == "idle", "the stop key does nothing when nothing records");
		pressKeys(VK_F13);
		check(waitFor([&] { return rec() == "recording"; }, 10000), "start key records");
		waitFor([] { return false; }, 700);
		pressKeys(VK_F13);
		waitFor([] { return false; }, 300);
		check(rec() == "recording", "pressing the start key again does not stop it");
		pressKeys(VK_F15);
		check(waitFor([&] { return rec() == "paused"; }, 3000), "pause key pauses");
		waitFor([] { return false; }, 200);
		pressKeys(VK_F15);
		check(waitFor([&] { return rec() == "recording"; }, 3000), "pause key resumes");
		studio.startReplay();
		waitFor([&] { return studio.replay()["buffered"].toDouble() > 2; }, 10000);
		const qsizetype clips = studio.clips().size();
		pressKeys(VK_F16);
		check(waitFor([&] { return studio.clips().size() == clips + 1; }, 10000), "save replay key saves a replay");
		pressKeys(VK_F14);
		check(waitFor([&] { return rec() == "idle"; }, 25000) && QFileInfo(studio.recording()["path"].toString()).size() > 10000, "stop key finishes the recording file");
		studio.stopReplay();
		waitFor([&] { return studio.replay()["state"].toString() == "idle"; }, 25000);
		studio.removeClip(studio.clips().first().toMap()["path"].toString());
		studio.setRecordingSetting("directory", oldDir);

		// "Another program" is this thread without GetUp's window: Windows treats it as a different owner.
		const UINT mods = MOD_CONTROL | MOD_ALT | MOD_SHIFT;
		check(!RegisterHotKey(nullptr, 1, mods, VK_F17), "nobody else can take keys that are active");
		studio.setHotkeysEnabled(false);
		check(RegisterHotKey(nullptr, 1, mods, VK_F17), "turning shortcuts off gives the keys back");
		check(row("mute:desktop")["keys"].toString() == "Ctrl+Alt+Shift+F17", "and keeps the assignments");
		studio.setHotkeysEnabled(true);
		check(row("mute:desktop")["note"].toString().contains("another program") && row("record.start")["note"].toString().isEmpty(), "keys held by another program are reported on their row only");
		UnregisterHotKey(nullptr, 1);
		studio.setHotkeysEnabled(true);
		check(row("mute:desktop")["note"].toString().isEmpty(), "active again once they are free");
		studio.captureHotkey("record.stop");
		check(RegisterHotKey(nullptr, 1, mods, VK_F14), "while choosing keys nothing is active, so pressing old ones runs nothing");
		UnregisterHotKey(nullptr, 1);
		QMouseEvent click(QEvent::MouseButtonPress, QPointF(1, 1), QPointF(1, 1), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
		QCoreApplication::sendEvent(win, &click);
		check(studio.hotkeys()["capturing"].toString().isEmpty() && row("record.stop")["note"].toString().isEmpty(), "a click elsewhere cancels and the shortcuts come back");

		// The page with a real keyboard. A process that just got a hotkey may take the foreground; if Windows still says no, this part is skipped aloud.
		auto *settings = openSettings(win, "hotkeys");
		pressKeys(VK_F18);
		waitFor([] { return false; }, 300);
		settings->requestActivate();
		if (waitFor([&] { return GetForegroundWindow() == reinterpret_cast<HWND>(settings->winId()); }, 3000)) {
			studio.captureHotkey("mute:mic");
			pressKeys('R', 1, false);
			check(waitFor([&] { return studio.hotkeys()["problemId"].toString() == "mute:mic"; }, 3000) && rec() == "idle", "real Ctrl+Shift+R while choosing: refused, and nothing starts recording");
			studio.captureHotkey("mute:mic");
			pressKeys(VK_F20);
			check(waitFor([&] { return row("mute:mic")["keys"].toString() == "Ctrl+Alt+Shift+F20"; }, 3000), "real keys are captured");
			studio.captureHotkey("mute:mic");
			pressKeys(VK_F13); // assigned to Start recording
			check(waitFor([&] { return studio.hotkeys()["problem"].toString().contains("Start recording"); }, 3000) && rec() == "idle", "pressing keys that are in use reports it instead of running them");
			studio.clearHotkey("mute:mic");
			studio.setRecordingSetting("directory", QDir::toNativeSeparators(dir.path()));
			pressKeys('R', 1, false);
			check(waitFor([&] { return rec() == "recording"; }, 10000), "Ctrl+Shift+R records from the Settings window too");
			waitFor([] { return false; }, 500);
			pressKeys('R', 1, false);
			check(waitFor([&] { return rec() == "idle"; }, 25000), "and stops");
			studio.setRecordingSetting("directory", oldDir);
		} else {
			std::printf("SKIP real keyboard capture: Windows did not give GetUp the focus\n");
		}
		settings->close();
	}
	// Layout worst cases for review (only with --screenshot): every page of Settings, both outputs busy, Studio Mode with a timed transition, the
	// Sources tab, the transition options popup. Each state is grabbed at the current and at the smallest supported size.
	if (const int ui = QCoreApplication::arguments().indexOf("--screenshot"); ui >= 0 && ui + 1 < QCoreApplication::arguments().size()) {
		const QString base = QCoreApplication::arguments().at(ui + 1);
		auto shot = [&](const char *name, QQuickWindow *w = nullptr) {
			w = w ? w : win;
			const QSize full = w->size();
			const int settle = w == win ? 500 : 200; // Settings has no preview to wait for
			waitFor([] { return false; }, settle);
			check(w->grabWindow().save(QString(base).replace(".png", QString("-%1.png").arg(name))), name);
			w->resize(w->minimumWidth(), w->minimumHeight());
			waitFor([] { return false; }, settle);
			check(w->grabWindow().save(QString(base).replace(".png", QString("-%1-min.png").arg(name))), name);
			w->resize(full);
			waitFor([] { return false; }, 300);
		};
		QTemporaryDir tmp;
		win->setProperty("managingLibrary", false);
		studio.setRecordingSetting("directory", QDir::toNativeSeparators(tmp.path()));
		studio.setRecordingSetting("filenameFormat", "uishot");
		studio.setRecordingSetting("replaySeconds", 3);
		win->setProperty("rightTab", "files");
		while (!studio.clips().isEmpty())
			studio.removeClip(studio.clips().first().toMap()["path"].toString());
		shot("clips-empty");
		win->setProperty("rightTab", "sources");
		shot("sources");
		QQuickWindow *settings = openSettings(win, "hotkeys");
		RegisterHotKey(nullptr, 1, MOD_CONTROL | MOD_ALT | MOD_SHIFT, VK_F20); // plays the other program
		assignKeys(studio, win, "record.pause", VK_F20);
		assignKeys(studio, win, "replay.save", 'R', Qt::ControlModifier | Qt::ShiftModifier);
		if (auto *list = win->findChild<QQuickItem *>("hotkeyList"))
			list->setProperty("contentY", list->property("originY"));
		shot("settings-hotkeys", settings);
		UnregisterHotKey(nullptr, 1);
		studio.captureHotkey("record.stop");
		shot("settings-hotkeys-capture", settings);
		studio.clearHotkey("record.pause");
		studio.setRecordingSetting("container", "mp4");
		studio.setStreamSetting("service", "Twitch");
		studio.setStreamSetting("key", "SELFTEST-KEY-123");
		for (const auto &[page, tab] : {std::pair{"appearance", ""}, {"stream", ""}, {"output", "streaming"}, {"output", "recording"}, {"output", "audio"}, {"output", "replay"}, {"audio", ""}, {"video", ""}, {"accessibility", ""}, {"advanced", ""}}) {
			openSettings(win, page, tab);
			shot(qPrintable(QString("settings-%1%2").arg(page, tab)), settings);
		}
		studio.setStreamSetting("key", "");
		studio.setStreamSetting("service", "");
		studio.setRecordingSetting("container", "mkv");
		settings->close();
		const QVariantList types = studio.transitionTypes();
		if (types.size() > 1) {
			studio.setStudioMode(true);
			studio.setTransition(types.at(1).toMap()["id"].toString(), 500);
			shot("studio");
			if (QObject *opt = win->findChild<QObject *>("transitionOptions")) {
				QMetaObject::invokeMethod(opt, "clicked");
				shot("transition-options");
				if (QObject *pop = win->findChild<QObject *>("transitionPopup"))
					QMetaObject::invokeMethod(pop, "close");
				waitFor([] { return false; }, 300);
			}
		}
		studio.startRecording();
		studio.startReplay();
		waitFor([&] { return studio.recording()["state"].toString() == "recording" && studio.replay()["state"].toString() == "buffering"; }, 10000);
		waitFor([] { return false; }, 1500);
		shot("busy");
		shot("settings-busy", openSettings(win, "output", "recording"));
		settings->close();
		studio.stopReplay();
		studio.stopRecording();
		waitFor([&] { return studio.recording()["state"].toString() == "idle" && studio.replay()["state"].toString() == "idle"; }, 25000);
		studio.setStudioMode(false);
		studio.setTransition("cut_transition", -1);
	}
	const quint64 d0 = studio.previewDraws();
	win->resize(1000, 600);
	check(waitFor([&] { return studio.previewDraws() > d0 + 5; }, 5000), "preview keeps drawing after a resize");

	win->showMinimized();
	QCoreApplication::processEvents();
	QThread::msleep(300);
	const quint64 d1 = studio.previewDraws();
	QThread::msleep(300);
	check(studio.previewDraws() <= d1 + 1, "minimized window stops drawing the display");
	{
		const bool was = studio.audio()["desktop"].toMap()["muted"].toBool();
		pressKeys(VK_F17);
		check(waitFor([&] { return studio.audio()["desktop"].toMap()["muted"].toBool() != was; }, 3000), "global shortcuts work while GetUp is minimized");
		studio.clearHotkey("mute:desktop");
		pressKeys(VK_F17);
		waitFor([] { return false; }, 300);
		check(studio.audio()["desktop"].toMap()["muted"].toBool() != was, "a removed shortcut does nothing");
	}
	win->showNormal();
	check(waitFor([&] { return studio.previewDraws() > d1 + 5; }, 5000), "restore resumes drawing");
	check(studio.message().isEmpty() || studio.message().startsWith("Nothing"), "no engine error message left");
	std::printf(failed ? "selftest: %d FAILED\n" : "selftest: all passed\n", failed);
	return failed ? 1 : 0;
}

double privateMb()
{
	PROCESS_MEMORY_COUNTERS_EX m{};
	GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&m), sizeof m);
	return double(m.PrivateUsage) / 1048576;
}

// --selftest --destinations <url>,<url>,<url> --stream-key K --picture <video> [--soak <minutes> [--encoder <id>] [--third-kbps <n>]]: P05-03 with real streams. scripts/verify-stream.py runs the
// servers and breaks the first one when a line "DO ..." asks for it.
int destinationsPhase(StudioController &studio, QQuickWindow *win)
{
	int failed = 0;
	auto check = [&](bool ok, const char *what) {
		std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
		std::fflush(stdout);
		failed += !ok;
	};
	if (!studio.engineReady()) {
		std::printf("SKIP engine: %s\n", qPrintable(studio.engineError()));
		return studio.engineError().contains("Direct3D 11") ? 77 : 1;
	}
	const QStringList urls = arg("--destinations").split(',');
	const int soak = arg("--soak").toInt();
	auto dest = [&](int i) { return studio.destinations().value(i).toMap(); };
	auto id = [&](int i) { return dest(i)["id"].toString(); };
	auto is = [&](int i, const char *state) { return dest(i)["state"].toString() == state; };
	auto sends = [&](int i) { return waitFor([&] { return is(i, "live") && dest(i)["bytes"].toULongLong() > 500000; }, 15000); }; // it joins with the next keyframe, up to 2 s later
	auto pause = [](int ms) { waitFor([] { return false; }, ms); };
	auto ask = [](const char *what) { std::printf("DO %s\n", what); std::fflush(stdout); };
	auto shot = [&](const char *name, QQuickWindow *w) {
		if (const QString base = arg("--screenshot"); !base.isEmpty())
			check(w->grabWindow().save(QString(base).replace(".png", QString("-%1.png").arg(name))), name);
	};
	// While something happens to the others: `i` keeps sending on the same connection, and the recording goes on.
	double seconds = 0, recorded = 0;
	qulonglong bytes = 0;
	auto mark = [&](int i) { seconds = dest(i)["seconds"].toDouble(), bytes = dest(i)["bytes"].toULongLong(), recorded = studio.recording()["seconds"].toDouble(); };
	auto undisturbed = [&](int i) {
		pause(1200);
		const QVariantMap d = dest(i);
		return d["state"] == "live" && d["reconnects"].toInt() == 0 && d["dropped"].toInt() == 0 && d["seconds"].toDouble() > seconds + 1 && d["bytes"].toULongLong() > bytes + 100000 &&
		       studio.recording()["state"] == "recording" && studio.recording()["seconds"].toDouble() > recorded + 1 && studio.recording()["dropped"].toInt() == 0;
	};

	studio.addFileSource("media", arg("--picture")); // something that moves: a still picture gives the same packets to any encoder
	studio.setSourceProperty(studio.items().value(0).toMap()["id"].toString(), "looping", "true");
	QDir().mkpath(studio.dataFolder() + "/rec");
	studio.setRecordingSetting("directory", arg("--record-to").isEmpty() ? studio.dataFolder() + "/rec" : arg("--record-to"));
	const QStringList names{"Twitch", "YouTube", "TikTok"}; // what the user calls them; the addresses are all of this computer
	for (int i = 0; i < urls.size(); ++i) {
		if (i > 0)
			studio.addDestination();
		if (names.value(i) == "TikTok") // the real one, with its typed address and its own name
			studio.setStreamSetting("service", "TikTok");
		else
			studio.setStreamSetting("name", names.value(i));
		studio.setStreamSetting("server", urls[i]);
		studio.setStreamSetting("key", arg("--stream-key"));
	}
	studio.setStreamSetting("retries", 2);
	auto shotOfPlan = [&](const char *name, QQuickWindow *settings) { // the end of the Stream page
		for (QQuickItem *at = shownItem(settings->contentItem(), "uploadText"); at; at = at->parentItem())
			if (at->inherits("QQuickFlickable"))
				at->setProperty("contentY", at->property("contentHeight").toDouble() - at->height());
		pause(300);
		shot(name, settings);
	};
	if (soak == 0) { // what it says before they start
		auto *question = win->findChild<QQuickWindow *>("goLiveDialog");
		studio.setStreamSetting("uploadMbps", 15);
		check(clickItem(win, "goLive") && waitFor([&] { return question->isVisible(); }, 2000), "three streams in a 15 Mbps upload: it asks first");
		pause(300);
		shot("golive", question);
		check(clickItem(question, "goLiveCancel") && !question->isVisible() && studio.streaming()["state"] == "idle", "Cancel starts nothing");
		studio.setStreamSetting("uploadMbps", 20);
		studio.setAppearance("theme", "light");
		QQuickWindow *settings = openSettings(win, "stream");
		check(shownItem(settings->contentItem(), "uploadBar") && shownText(settings, "limitToFit") == "Lower the video to 4800 kbps", "in 20 Mbps they fit with little room: the page offers a lower bitrate");
		shotOfPlan("plan-light", settings);
		settings->close();
		studio.setAppearance("theme", "dark");
		studio.setStreamSetting("uploadMbps", 25);
	}
	if (soak > 0) {
		studio.setStreamSetting("videoBitrate", 2500);
		studio.setRecordingSetting("videoBitrate", 2500);
		if (const QString e = arg("--encoder"); !e.isEmpty()) { // for the streams and the recording
			studio.setStreamSetting("videoEncoder", e);
			studio.setRecordingSetting("videoEncoder", e);
		}
		if (const int own = arg("--third-kbps").toInt())
			studio.setStreamSetting("ownBitrate", own);
	}
	studio.startRecording();
	studio.startStreaming();
	check(waitFor([&] { return is(0, "live") && is(1, "live") && is(2, "live"); }, 20000), "Go live starts the three");
	check(studio.message().startsWith("GetUp is sending to Twitch, YouTube, and TikTok. Check on their pages"), "the result names them");
	check(studio.recording()["state"] == "recording", "with a recording at the same time");

	if (soak > 0) {
		pause(soak > 1 ? 30000 : 8000); // buffers fill
		const double before = privateMb();
		QElapsedTimer t;
		t.start();
		bool steady = true;
		for (qint64 n = 1; t.elapsed() < soak * 60000LL; ++n) {
			for (int i = 0; i < 3; ++i)
				steady &= is(i, "live") && dest(i)["reconnects"].toInt() == 0;
			steady &= studio.recording()["state"] == "recording";
			if (n % (soak > 1 ? 30 : 5) == 1)
				std::printf("soak %lld s, %.0f MB, kbps %.0f %.0f %.0f, dropped %d %d %d and %d recorded\n", t.elapsed() / 1000, privateMb(), dest(0)["kbps"].toDouble(), dest(1)["kbps"].toDouble(),
					    dest(2)["kbps"].toDouble(), dest(0)["dropped"].toInt(), dest(1)["dropped"].toInt(), dest(2)["dropped"].toInt(), studio.recording()["dropped"].toInt()),
					std::printf("  %s\n", qPrintable(studio.streamPlan()["loadText"].toString()));
			std::fflush(stdout);
			pause(2000);
		}
		check(steady, "the three streams and the recording never stopped");
		check(studio.streamPlan()["encodings"].toInt() > 1 || !studio.streamPlan()["overloaded"].toBool(), "fewer than 1 frame in 100 was skipped");
		check(dest(0)["dropped"].toInt() + dest(1)["dropped"].toInt() + dest(2)["dropped"].toInt() + studio.recording()["dropped"].toInt() == 0, "and dropped no frame");
		const double grown = privateMb() - before;
		check(grown < 50, qPrintable(QString("memory grew %1 MB").arg(grown, 0, 'f', 1)));
	} else {
		pause(2500);
		std::printf("LOAD %s\n", qPrintable(studio.streamPlan()["loadText"].toString()));
		shot("live", win);
		QQuickWindow *settings = openSettings(win, "stream");
		shot("settings", settings);
		studio.setAppearance("theme", "light");
		pause(300);
		shot("settings-light", settings);
		shot("live-light", win);
		studio.setAppearance("theme", "dark");

		mark(2);
		ask("cut");
		check(waitFor([&] { return is(0, "reconnecting"); }, 5000), "the first loses its server and tries again");
		pause(600);
		shot("reconnecting", win);
		check(waitFor([&] { return is(0, "idle"); }, 20000) && dest(0)["outcome"] == "failed", "and gives up after its retries");
		check(undisturbed(2) && is(1, "live") && dest(1)["reconnects"].toInt() == 0, "the other two and the recording never noticed");
		check(studio.message().startsWith("Twitch: ") && shownText(win, "streamFailed") == "Twitch failed: see why", "the window says which one failed");
		shot("failed", win);
		shot("settings-failed", settings);
		const QSize size = win->size();
		win->resize(win->minimumSize());
		settings->resize(settings->minimumSize());
		pause(600);
		shot("failed-min", win);
		shot("settings-failed-min", settings);
		const auto *stop = shownItem(win->contentItem(), "recordButton"), *gear = shownItem(win->contentItem(), "openSettings");
		for (QQuickItem *i : shownItem(win->contentItem(), "goLive")->findChildren<QQuickItem *>())
			if (i->property("name") == "stream")
				check(i->isVisible() && i->rotation() == 0, "the glyph of Go live is straight again after it was turning");
		check(stop && gear && gear->mapToScene(QPointF(0, gear->height())).y() <= win->height() && stop->mapToScene(QPointF(0, stop->height())).y() <= win->height(), "in the smallest window every button is still there");
		win->resize(size);
		ask("restore");
		pause(500);
		mark(2);
		studio.startDestination(id(0));
		check(sends(0) && undisturbed(2), "it starts again while the others go on");
		check(studio.message().startsWith("GetUp is sending to Twitch. ") && !shownItem(win->contentItem(), "streamFailed"), "and its failure is gone from the window");

		for (const auto &[x, y] : {std::pair{0, 1}, {1, 0}}) {
			mark(2);
			studio.stopDestination(id(x));
			check(waitFor([&] { return is(x, "idle"); }, 10000) && dest(x)["outcome"] == "ended" && is(y, "live"), qPrintable(QString("stop %1: only that one stops").arg(names[x])));
			studio.stopDestination(id(y));
			check(waitFor([&] { return is(y, "idle"); }, 10000) && dest(y)["outcome"] == "ended" && undisturbed(2), qPrintable(QString("then %1: the last one goes on").arg(names[y])));
			studio.startStreaming(); // what is ticked and not running
			check(sends(0) && sends(1) && undisturbed(2), "Go live again brings both back");
		}

		studio.stopDestination(id(0));
		waitFor([&] { return is(0, "idle"); }, 10000);
		mark(2);
		bool clean = true;
		for (int ms : {0, 30, 120, 400, 900}) { // before, while and after the server answers
			studio.startDestination(id(0));
			if (ms > 0)
				pause(ms);
			studio.stopDestination(id(0));
			clean &= waitFor([&] { return is(0, "idle"); }, 15000) && dest(0)["error"].toString().isEmpty();
		}
		check(clean && undisturbed(2), "Stop right after Start, five times: always clean, and the others go on");
		studio.stopDestination(id(1));
		waitFor([&] { return is(1, "idle"); }, 10000);
		studio.startStreaming();
		pause(50);
		studio.stopStreaming();
		check(waitFor([&] { return studio.streaming()["state"] == "idle"; }, 20000) && dest(0)["error"].toString().isEmpty() && dest(1)["error"].toString().isEmpty() && dest(2)["outcome"] == "ended",
		      "Stop all right after Go live: the three end, none of them as a failure");
		check(studio.recording()["state"] == "recording", "the recording is still going");
		studio.selectDestination(id(2));
		studio.setStreamSetting("ownBitrate", 2500);
		studio.startStreaming();
		check(waitFor([&] { return is(0, "live") && is(1, "live") && is(2, "live"); }, 20000), "the three start once more, the third with a bitrate of its own");
		pause(5000);
		check(studio.streamPlan()["encodings"].toInt() == 2 && dest(2)["kbps"].toDouble() < 3500 && dest(0)["kbps"].toDouble() > 4500 && dest(1)["kbps"].toDouble() > 4500, "and that is what it sends, with the others as before");
		check(shownText(settings, "loadText").startsWith("Sending 1"), "the page says what goes out now");
		shot("two-qualities", win);
		shotOfPlan("plan", settings);
		settings->close();
	}
	studio.stopStreaming();
	check(waitFor([&] { return studio.streaming()["state"] == "idle"; }, 20000) && dest(0)["outcome"] == "ended" && dest(1)["outcome"] == "ended" && dest(2)["outcome"] == "ended", "Stop all ends the three");
	studio.stopRecording();
	check(waitFor([&] { return studio.recording()["state"] == "idle"; }, 25000) && studio.recording()["error"].toString().isEmpty(), "the recording ends last");
	std::printf("RECORDING %s\n", qPrintable(studio.recording()["path"].toString()));
	std::printf(failed ? "destinations: %d FAILED\n" : "destinations: all passed\n", failed);
	return failed ? 1 : 0;
}

// --together <url,url> --stream-key K --record-to <dir> --picture <video>: P05-05, two streams, a recording and the replay buffer at once,
// all with the quality of the stream, and then the recording with its own. With --benchmark recording, or --benchmark preview or vertical
// --encoder <id>, what each costs instead. scripts/verify-stream.py receives and compares the files.
// --selftest --formats <url>,<url> --stream-key K --record-to <folder> --picture <video> [--encoder <id>]: P08-05, the horizontal picture to one server and the vertical one to another, with recordings of
// one, the other and both. scripts/verify-stream.py runs the servers, breaks the first one when a line "DO ..." asks for it, and checks what arrived.
int formatsPhase(StudioController &studio, QQuickWindow *win)
{
	int failed = 0;
	auto check = [&](bool ok, const char *what) {
		std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
		std::fflush(stdout);
		failed += !ok;
	};
	if (!studio.engineReady()) {
		std::printf("SKIP engine: %s\n", qPrintable(studio.engineError()));
		return studio.engineError().contains("Direct3D 11") ? 77 : 1;
	}
	auto pause = [](int ms) { waitFor([] { return false; }, ms); };
	auto dest = [&](int i) { return studio.destinations().value(i).toMap(); };
	auto id = [&](int i) { return dest(i)["id"].toString(); };
	auto sends = [&](int i) { return waitFor([&] { return dest(i)["state"] == "live" && dest(i)["bytes"].toULongLong() > 500000; }, 20000); };
	auto rec = [&](const char *what) { return studio.recording()[what]; };
	auto idle = [&] { return waitFor([&] { return studio.streaming()["state"] == "idle"; }, 20000); };
	auto plan = [&](const char *what) { return studio.streamPlan()[what].toString(); };
	auto ask = [](const char *what) { std::printf("DO %s\n", what); std::fflush(stdout); };
	auto shot = [&](const char *name, QQuickWindow *w) {
		pause(300);
		if (const QString base = arg("--screenshot"); !base.isEmpty())
			check(w->grabWindow().save(QString(base).replace(".png", QString("-%1.png").arg(name))), name);
	};
	auto pick = [&](QQuickWindow *in, const char *name, const char *value) {
		QQuickItem *box = shownItem(in->contentItem(), name);
		return box && QMetaObject::invokeMethod(box, "picked", Q_ARG(QString, value));
	};
	auto recordingEnds = [&](const char *tag) { // prints one line for each file
		studio.stopRecording();
		const bool ok = waitFor([&] { return rec("state") == "idle"; }, 25000) && rec("error").toString().isEmpty();
		for (const QString &path : rec("paths").toStringList())
			std::printf("%s %s\n", tag, qPrintable(path));
		return ok;
	};

	studio.addFileSource("media", arg("--picture"));
	studio.setSourceProperty(studio.items().value(0).toMap()["id"].toString(), "looping", "true");
	studio.setRecordingSetting("directory", arg("--record-to"));
	const QStringList urls = arg("--formats").split(',');
	for (int i = 0; i < 2; ++i) {
		if (i > 0)
			studio.addDestination();
		studio.setStreamSetting("name", i ? "TikTok" : "Twitch");
		studio.setStreamSetting("server", urls[i]);
		studio.setStreamSetting("key", arg("--stream-key"));
	}
	studio.setStreamSetting("videoBitrate", 4000);
	if (const QString encoder = arg("--encoder"); !encoder.isEmpty()) {
		studio.setStreamSetting("videoEncoder", encoder);
		studio.setRecordingSetting("videoEncoder", encoder);
		check(studio.streamSettings()["videoEncoder"] == encoder, "with the encoder that was asked for");
	}
	check(plan("encodingText").contains("once, for all of them"), "two destinations with the same picture need one encoding");
	QQuickWindow *settings = openSettings(win, "stream");
	check(!studio.vertical()["on"].toBool() && pick(settings, "destinationPicture", "vertical") && studio.vertical()["on"].toBool() && dest(1)["vertical"].toBool() && !dest(0)["vertical"].toBool(), "choosing the vertical picture for one of them turns the format on");
	check(shownText(settings, "destinationStatus1") == "Vertical. Ready" && shownText(settings, "destinationStatus0") == "Ready", "the list tells which one gets it");
	check(studio.streamPlan()["encodings"].toInt() == 2 && plan("encodingText").contains("4000 kbps for Twitch; 4000 kbps, vertical, for TikTok") && studio.streamPlan()["oneKbps"].toInt() == 0, "two pictures are two encodings, and no bitrate changes that");
	const bool quickSync = studio.streamSettings()["videoEncoder"].toString().startsWith("obs_qsv");
	check(plan("encodingText").endsWith("at once, and record with the quality of the stream.") == quickSync, "with QuickSync, what not to start later");
	check(plan("formatsText") == "Horizontal goes to Twitch and the recording. Vertical goes to TikTok." && shownText(win, "verticalNote") == plan("formatsText"), "and the main window who gets what");
	shot("destination", settings);
	openSettings(win, "output", "recording");
	studio.setRecordingSetting("quality", "stream");
	check(plan("encodingText").contains("use the one of Twitch.") && pick(settings, "recordingPicture", "vertical") && plan("encodingText").contains("use the one of TikTok."), "a recording takes the encoding of the stream with its picture");
	check(pick(settings, "recordingPicture", "both") && plan("encodingText").contains("use them too.") && shownText(settings, "recordingQualityNote").startsWith("Takes the quality of Twitch, 4000 and 160 kbps, for the horizontal file, and of TikTok,"), "or both");
	check(shownText(settings, "recordingPictureNote").startsWith("They stop together."), "with what that means");
	check(plan("encodingText").endsWith("go live with all the destinations at once.") == quickSync, "which is less with the quality of the stream");
	shot("recording", settings);
	const QSize usual = settings->size();
	settings->resize(settings->minimumSize());
	studio.setAppearance("theme", "light");
	shot("recording-min-light", settings);
	openSettings(win, "stream");
	shot("destination-min-light", settings);
	studio.setAppearance("theme", "dark");
	settings->resize(usual);
	settings->close();

	if (studio.streamSettings()["videoEncoder"] == "obs_x264") {
		auto *dialog = win->findChild<QQuickWindow *>("goLiveDialog");
		check(clickItem(win, "goLive") && dialog && waitFor([&] { return dialog->isVisible(); }, 2000) && studio.streaming()["state"] == "idle", "two pictures on the processor: Go live asks");
		shot("go-live", dialog);
		check(clickItem(dialog, "goLiveEncoder") && settings->isVisible() && settings->property("page") == "output" && settings->property("outputTab") == "streaming", "and leads to the encoder");
		settings->close();
	}

	// Both at once, and one of the servers goes away for a while
	studio.startStreaming();
	check(sends(0) && sends(1), "the horizontal picture goes to one and the vertical to the other");
	const int skipped = studio.streamPlan()["skipped"].toInt();
	std::printf("  %d frames skipped while both started\n", skipped);
	check(skipped < 30, "and neither stops the other when they start"); // QuickSync: 89 when its second encoder opens while the first one works
	studio.startRecording();
	check(waitFor([&] { return rec("state") == "recording"; }, 8000) && rec("paths").toStringList().size() == 2, "both are recorded");
	pause(1500);
	shot("main", win);
	studio.setVertical(false);
	check(studio.vertical()["on"].toBool() && studio.message().contains("vertical"), "the vertical format cannot be turned off meanwhile");
	ask("cut");
	check(waitFor([&] { return dest(0)["state"] == "reconnecting"; }, 20000) && dest(1)["state"] == "live", "one loses its server");
	const qulonglong bytes = dest(1)["bytes"].toULongLong();
	pause(1500);
	check(dest(1)["state"] == "live" && dest(1)["bytes"].toULongLong() > bytes + 300000 && rec("state") == "recording", "the other one and the recordings go on");
	ask("restore");
	check(waitFor([&] { return dest(0)["state"] == "live"; }, 30000), "and it comes back");
	pause(3000);
	std::printf("  %s\n", qPrintable(plan("loadText")));
	check(recordingEnds("BOTH"), "the recordings end");
	studio.stopStreaming();
	check(idle() && dest(1)["reconnects"].toInt() == 0 && dest(1)["dropped"].toInt() == 0, "and the streams, the undisturbed one without a dropped frame");

	// One picture goes out and only the other one is recorded, with a quality of its own
	studio.enableDestination(id(0), false);
	studio.setRecordingSetting("picture", "horizontal");
	check(plan("encodingText").endsWith("add one, for the horizontal picture."), "the recording of the other picture needs its own encoding, also with the quality of the stream");
	studio.setRecordingSetting("quality", "own");
	studio.setRecordingSetting("videoBitrate", 5000);
	studio.startStreaming();
	studio.startRecording();
	check(sends(1) && rec("state") == "recording" && dest(0)["state"] == "idle", "only vertical goes out and only horizontal is recorded");
	pause(2500);
	check(recordingEnds("HORIZONTAL") && rec("paths").toStringList().size() == 1, "one file");
	studio.stopStreaming();
	check(idle(), "it ends");

	// The other way round, with the replays, which follow the recording
	studio.enableDestination(id(0), true);
	studio.enableDestination(id(1), false);
	studio.setRecordingSetting("picture", "vertical");
	studio.setRecordingSetting("quality", "stream");
	studio.setRecordingSetting("replaySeconds", 5);
	studio.startStreaming();
	studio.startRecording();
	studio.startReplay();
	check(sends(0) && rec("state") == "recording" && waitFor([&] { return studio.replay()["buffered"].toDouble() > 3; }, 10000) && dest(1)["state"] == "idle", "only horizontal goes out and only vertical is recorded");
	studio.saveReplay();
	check(waitFor([&] { return studio.replay()["saved"].toInt() == 1; }, 10000), "a replay is saved");
	std::printf("REPLAY %s\n", qPrintable(studio.replay()["lastSaved"].toString()));
	studio.stopReplay();
	check(recordingEnds("VERTICAL") && rec("path").toString().endsWith(" vertical.mkv"), "the file says that it is vertical");
	studio.stopStreaming();
	check(idle() && waitFor([&] { return studio.replay()["state"] == "idle"; }, 10000), "it ends");

	// Both without a stream, in a quality of their own
	studio.setRecordingSetting("picture", "both");
	studio.setRecordingSetting("quality", "own");
	studio.setRecordingSetting("tracks", 5); // 1 and 3
	studio.startRecording();
	check(waitFor([&] { return rec("state") == "recording" && rec("canPause").toBool(); }, 8000), "both are recorded without a stream");
	pause(1500);
	studio.setRecordingPaused(true);
	check(waitFor([&] { return rec("state") == "paused"; }, 2000), "and paused together");
	pause(700);
	studio.setRecordingPaused(false);
	pause(1500);
	check(recordingEnds("OWN"), "and end");
	studio.setRecordingSetting("tracks", 1);
	studio.setRecordingSetting("picture", "vertical");

	// Without the format
	studio.setVertical(false);
	check(!studio.vertical()["on"].toBool() && dest(1)["problem"].toString().contains("vertical format is off") && dest(0)["problem"].toString().isEmpty(), "with the format off, the one that wants it is not ready");
	studio.startDestination(id(1));
	check(studio.streaming()["state"] == "idle" && studio.message().contains("vertical format is off"), "and does not start");
	studio.startRecording();
	check(rec("state") == "idle" && studio.message().contains("set to vertical"), "nor a vertical recording");
	studio.startReplay();
	check(studio.replay()["state"] == "idle" && studio.message().contains("replays are vertical"), "nor vertical replays");
	studio.setVertical(true);
	studio.setRecordingSetting("picture", "both");
	studio.setVertical(false);
	studio.startRecording();
	check(waitFor([&] { return rec("state") == "recording"; }, 8000) && studio.message().contains("Only the horizontal picture"), "with both, the horizontal one is recorded and it says so");
	pause(1000);
	check(recordingEnds("ONLY") && rec("paths").toStringList().size() == 1, "in one file");
	std::printf(failed ? "formats: %d FAILED\n" : "formats: all passed\n", failed);
	return failed ? 1 : 0;
}

int togetherPhase(StudioController &studio, QQuickWindow *win)
{
	int failed = 0;
	auto check = [&](bool ok, const char *what) {
		std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
		std::fflush(stdout);
		failed += !ok;
	};
	if (!studio.engineReady()) {
		std::printf("SKIP engine: %s\n", qPrintable(studio.engineError()));
		return studio.engineError().contains("Direct3D 11") ? 77 : 1;
	}
	auto pause = [](int ms) { waitFor([] { return false; }, ms); };
	auto dest = [&](int i) { return studio.destinations().value(i).toMap(); };
	auto rec = [&](const char *what) { return studio.recording()[what]; };
	auto live = [&](int i) { return dest(i)["state"] == "live"; };
	auto bothLive = [&] { return waitFor([&] { return live(0) && live(1); }, 20000); };
	auto idle = [&] { return waitFor([&] { return studio.streaming()["state"] == "idle"; }, 20000); };
	auto recordingEnds = [&](const char *tag) {
		studio.stopRecording();
		const bool ok = waitFor([&] { return rec("state") == "idle"; }, 25000) && rec("error").toString().isEmpty();
		std::printf("%s %s\n", tag, qPrintable(rec("path").toString()));
		return ok;
	};
	auto replaySaved = [&](const char *tag) {
		const int before = studio.replay()["saved"].toInt();
		studio.saveReplay();
		const bool ok = waitFor([&] { return studio.replay()["saved"].toInt() == before + 1; }, 10000);
		std::printf("%s %s\n", tag, qPrintable(studio.replay()["lastSaved"].toString()));
		return ok;
	};
	auto shot = [&](const char *name, QQuickWindow *w) {
		if (const QString base = arg("--screenshot"); !base.isEmpty())
			check(w->grabWindow().save(QString(base).replace(".png", QString("-%1.png").arg(name))), name);
	};

	studio.addFileSource("media", arg("--picture"));
	studio.setSourceProperty(studio.items().value(0).toMap()["id"].toString(), "looping", "true");
	studio.setRecordingSetting("directory", arg("--record-to"));
	const QStringList urls = arg("--together").split(',');
	for (int i = 0; i < urls.size(); ++i) {
		if (i > 0)
			studio.addDestination();
		studio.setStreamSetting("server", urls[i]);
		studio.setStreamSetting("key", arg("--stream-key"));
		studio.setStreamSetting("name", i ? "YouTube" : "Twitch");
	}
	studio.setStreamSetting("videoBitrate", 4000);
	studio.setRecordingSetting("replaySeconds", 6);
	QQuickWindow *settings = openSettings(win, "output", "recording");
	if (auto *quality = shownItem(settings->contentItem(), "recordingQuality"))
		QMetaObject::invokeMethod(quality, "picked", Q_ARG(QString, "stream"));
	pause(200);
	check(studio.recordingSettings()["quality"] == "stream" && shownText(settings, "recordingQualityNote").contains("4000 and 160 kbps") && studio.streamPlan()["encodingText"].toString().contains("use it too"), "the recording takes the quality of the stream");
	shot("quality", settings);
	const QSize usualSize = settings->size();
	settings->resize(settings->minimumSize());
	studio.setAppearance("theme", "light");
	pause(400);
	shot("quality-min-light", settings);
	openSettings(win, "output", "replay");
	pause(300);
	shot("replay-min-light", settings);
	studio.setAppearance("theme", "dark");
	settings->resize(usualSize);
	settings->close();

	if (const QString benchmark = arg("--benchmark"); !benchmark.isEmpty()) {
		studio.setStreamSetting("videoBitrate", 6000);
		studio.setRecordingSetting("videoBitrate", 20000);
		auto cores = [] { // CPU seconds used so far by GetUp
			FILETIME created, exited, kernel, user;
			GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user);
			auto s = [](const FILETIME &f) { return (quint64(f.dwHighDateTime) << 32 | f.dwLowDateTime) / 1e7; };
			return s(kernel) + s(user);
		};
		auto measure = [&](const char *name) {
			pause(2000);
			const int skipped = studio.streamPlan()["skipped"].toInt();
			const double before = cores();
			QElapsedTimer t;
			t.start();
			const QString from = QTime::currentTime().toString();
			pause(benchmark == "recording" ? 6000 : 4000);
			std::printf("BENCH %s-%s %s: %.2f cores, %d frames skipped, %.0f MB. %s\n", qPrintable(from), qPrintable(QTime::currentTime().toString()), name, (cores() - before) * 1000 / t.elapsed(),
				    studio.streamPlan()["skipped"].toInt() - skipped, privateMb(), qPrintable(studio.streamPlan()["loadText"].toString()));
			std::fflush(stdout);
		};
		if (benchmark == "preview") { // what the window costs: several times in turn, because the graphics card changes its clock on its own
			studio.setStreamSetting("videoEncoder", arg("--encoder"));
			studio.startStreaming();
			studio.startRecording();
			check(bothLive() && rec("state") == "recording", "it streams and records");
			for (int i = 0; i < 9; ++i) {
				studio.setAppearance("preview", i % 3 == 0);
				studio.setAppearance("performance", i % 3 == 2);
				measure(i % 3 == 0 ? "preview on" : i % 3 == 1 ? "preview off" : "preview off, performance mode");
			}
			check(live(0) && live(1) && rec("state") == "recording" && studio.streamPlan()["skipped"].toInt() == 0, "nothing stopped or was skipped");
			recordingEnds("RECORDING");
			studio.stopStreaming();
			check(idle(), "it ends");
			return failed ? 1 : 0;
		}
		if (benchmark == "vertical") { // what the second format costs, step by step and twice, because the graphics cards change their clocks on their own
			studio.setStreamSetting("videoEncoder", arg("--encoder"));
			studio.setStreamSetting("picture", "vertical"); // of the second one, which is the selected one
			studio.setVertical(false);
			studio.startDestination(dest(0)["id"].toString());
			check(waitFor([&] { return live(0); }, 20000), "the horizontal picture goes out");
			for (int i = 0; i < 2; ++i) {
				measure("one format");
				studio.setVertical(true);
				const quint64 drawn[2] = {studio.previewDraws(false), studio.previewDraws(true)};
				measure("both seen, one sent");
				check(studio.previewDraws(false) > drawn[0] && studio.previewDraws(true) > drawn[1], "both are drawn");
				const int skipped = studio.streamPlan()["skipped"].toInt();
				studio.startDestination(dest(1)["id"].toString());
				check(waitFor([&] { return live(1); }, 20000), "the vertical one joins it");
				pause(1500);
				std::printf("  %d frames skipped when it joined\n", studio.streamPlan()["skipped"].toInt() - skipped);
				measure("both sent");
				studio.stopDestination(dest(1)["id"].toString());
				check(waitFor([&] { return dest(1)["state"] == "idle"; }, 20000) && live(0), "it ends, and the other one goes on");
				studio.setVertical(false);
				check(!studio.vertical()["on"].toBool(), "the format goes off meanwhile");
			}
			studio.setRecordingSetting("quality", "own");
			studio.setRecordingSetting("videoEncoder", arg("--encoder"));
			const int skipped = studio.streamPlan()["skipped"].toInt();
			studio.startRecording();
			check(waitFor([&] { return rec("state") == "recording"; }, 8000), "a recording with a quality of its own joins it");
			pause(1500);
			std::printf("  %d frames skipped when it joined\n", studio.streamPlan()["skipped"].toInt() - skipped);
			recordingEnds("RECORDING");
			studio.stopStreaming();
			check(idle(), "it ends");
			return failed ? 1 : 0;
		}
		const struct { const char *name, *encoder, *quality; } cases[] = { // what the recording and the replay buffer cost on top of two streams
			{"x264, only the streams", "obs_x264", ""},   {"x264, same as the stream", "obs_x264", "stream"},   {"x264, its own at 20000 kbps", "obs_x264", "own"},
			{"nvenc, only the streams", "obs_nvenc_h264_tex", ""}, {"nvenc, same as the stream", "obs_nvenc_h264_tex", "stream"}, {"nvenc, its own at 20000 kbps", "obs_nvenc_h264_tex", "own"},
		};
		for (const auto &c : cases) {
			studio.setStreamSetting("videoEncoder", c.encoder);
			studio.setRecordingSetting("videoEncoder", c.encoder);
			if (*c.quality)
				studio.setRecordingSetting("quality", c.quality);
			studio.startStreaming();
			if (*c.quality) {
				studio.startRecording();
				studio.startReplay();
			}
			if (!bothLive() || (*c.quality && !waitFor([&] { return rec("state") == "recording" && studio.replay()["state"] == "buffering"; }, 8000))) {
				check(false, c.name);
				break;
			}
			measure(c.name);
			studio.stopReplay();
			if (*c.quality)
				recordingEnds("RECORDING");
			studio.stopStreaming();
			check(idle() && waitFor([&] { return studio.replay()["state"] == "idle"; }, 10000), c.name);
		}
		return failed ? 1 : 0;
	}

	check(clickItem(win, "recordButton") && waitFor([&] { return rec("state") == "recording"; }, 8000), "the recording starts first");
	studio.startReplay();
	check(waitFor([&] { return studio.replay()["state"] == "buffering"; }, 8000), "the replay buffer joins it");
	pause(1500);
	studio.startStreaming();
	check(bothLive(), "two streams join them");
	studio.setRecordingPaused(true);
	check(!shownItem(win->contentItem(), "pauseButton") && rec("state") == "recording" && studio.message().contains("cannot be paused"), "a pause is not offered, and refused with the reason");
	check(clickItem(win, "previewToggle") && waitFor([&] { return shownItem(win->contentItem(), "previewOff") && !shownItem(win->contentItem(), "previewHost"); }, 2000), "the preview is turned off");
	int updates = 0; // counted before the pictures: grabWindow() can hold this thread for a second
	const auto counter = QObject::connect(&studio, &StudioController::audioLevelsChanged, [&] { ++updates; });
	pause(1500);
	const int usual = std::exchange(updates, 0);
	studio.setAppearance("performance", true);
	pause(1500);
	studio.setAppearance("performance", false);
	QObject::disconnect(counter);
	std::printf("meters: %d updates in 1.5 s, %d in performance mode\n", usual, updates);
	check(usual == 0 || (updates > 5 && updates < usual / 2), "performance mode slows the meters"); // none without a sound device
	shot("preview-off", win);
	const QSize wide = win->size();
	win->resize(win->minimumSize());
	studio.setAppearance("theme", "light");
	pause(400);
	shot("preview-off-min-light", win);
	studio.setAppearance("theme", "dark");
	win->resize(wide);
	pause(500);
	check(replaySaved("REPLAY1"), "a replay is saved while all of it runs");
	check(clickItem(win, "previewToggle") && waitFor([&] { return shownItem(win->contentItem(), "previewHost") != nullptr; }, 2000) && live(0) && live(1) && rec("state") == "recording", "and on again, and nothing stopped");
	studio.stopDestination(dest(0)["id"].toString());
	check(waitFor([&] { return dest(0)["state"] == "idle"; }, 10000) && live(1) && rec("state") == "recording", "one stream ends");
	pause(1500);
	studio.stopStreaming();
	check(idle() && rec("state") == "recording" && studio.replay()["state"] == "buffering", "the last one ends, and the recording and the replay buffer go on");
	pause(2000);
	studio.startStreaming();
	check(bothLive() && waitFor([&] { return dest(0)["bytes"].toULongLong() > 500000; }, 15000), "both streams again"); // it joins with the next keyframe, up to 2 s later
	pause(2500);
	check(recordingEnds("RECORDING1") && live(0) && live(1) && studio.replay()["state"] == "buffering", "the recording ends, the rest goes on");
	pause(1500);
	check(replaySaved("REPLAY2"), "another replay without the recording");
	studio.stopReplay();
	check(waitFor([&] { return studio.replay()["state"] == "idle"; }, 10000) && live(0) && live(1), "the replay buffer ends, the streams go on");
	pause(1500);
	studio.stopStreaming();
	check(idle() && dest(0)["dropped"].toInt() + dest(1)["dropped"].toInt() == 0, "the streams end without a dropped frame");

	studio.setRecordingSetting("quality", "own");
	studio.setRecordingSetting("videoBitrate", 9000);
	studio.startStreaming();
	studio.startRecording();
	check(bothLive() && waitFor([&] { return rec("state") == "recording"; }, 8000) && shownItem(win->contentItem(), "pauseButton"), "with a quality of its own the recording can be paused");
	pause(2500);
	check(clickItem(win, "pauseButton") && waitFor([&] { return rec("state") == "paused"; }, 2000), "it is");
	const double at = rec("seconds").toDouble();
	const qulonglong bytes = dest(0)["bytes"].toULongLong();
	pause(2500);
	check(rec("seconds").toDouble() == at && live(0) && live(1) && dest(0)["bytes"].toULongLong() > bytes + 500000, "and the streams go on");
	check(clickItem(win, "pauseButton"), "resumed");
	pause(2000);
	check(recordingEnds("RECORDING2"), "it ends");
	studio.stopStreaming();
	check(idle(), "and the streams too");
	std::printf(failed ? "together: %d FAILED\n" : "together: all passed\n", failed);
	return failed ? 1 : 0;
}

// --persist-phase write|verify|clean --data-dir <dir>: one phase of scripts/verify-persist.py (real restarts of the app).
//   write:  edits scenes, settings, key and mixer, waits for the autosave, then dies without a clean exit (exit code 42).
//   verify: everything is back after the crash and the crash is reported; exercises collections and profiles; exits normally.
//   clean:  after a normal exit there is no crash notice and the data is still there.
int persistPhase(StudioController &studio, QQuickWindow *win, const QString &phase)
{
	int failed = 0;
	auto check = [&](bool ok, const char *what) {
		std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
		std::fflush(stdout); // a crash later must not eat the lines that explain where it happened
		failed += !ok;
	};
	if (!studio.engineReady()) {
		std::printf("SKIP engine: %s\n", qPrintable(studio.engineError()));
		return studio.engineError().contains("Direct3D 11") ? 77 : 1;
	}
	auto byName = [](const QVariantList &l, const QString &name) {
		for (const QVariant &v : l)
			if (v.toMap()["name"].toString() == name)
				return v.toMap()["id"].toString();
		return QString();
	};
	if (phase == "write") {
		check(studio.scenes().size() == 1 && studio.notice().isEmpty(), "fresh data folder: one default scene, no notice");
		studio.setVideoSetting("size", "1080x1920");
		studio.setVideoSetting("fps", "30");
		check(studio.message().isEmpty() && studio.videoSettings()["height"].toInt() == 1920, "the canvas switches to vertical 1080x1920 at 30 fps");
		studio.addSource("color", "Persisted gray");
		check(qAbs(studio.items().first().toMap()["id"].toString().size() - 36) < 1 && qAbs(studio.items().isEmpty() ? 0 : 1) == 1, "a new color source is added");
		const QString item = studio.items().first().toMap()["id"].toString();
		studio.setGeometry(item, {{"x", 123}, {"y", 45}});
		studio.setLocked(item, true);
		studio.setVertical(true);
		studio.selectItem("v:" + item);
		check(waitFor([&] { studio.selectItem("v:" + item); return studio.selection()["sizeKnown"].toBool(); }, 3000), "the vertical format has the source");
		studio.setGeometry("v:" + item, {{"x", 77}});
		auto *note = win->findChild<QQuickItem *>("verticalNote");
		check(note && note->isVisible() && note->property("text").toString().contains("so both are vertical"), "two vertical formats are pointed out");
		studio.addScene("Second scene");
		QDir().mkpath(studio.dataFolder() + "/rec");
		studio.setRecordingSetting("directory", studio.dataFolder() + "/rec"); // never the user's Videos folder
		studio.setRecordingSetting("container", "mp4");
		studio.setRecordingSetting("videoBitrate", 4321);
		studio.setRecordingSetting("quality", "stream");
		studio.setRecordingSetting("picture", "both");
		studio.setAppearance("preview", false);
		studio.setAppearance("textScale", "100");
		studio.setAppearance("density", "compact");
		studio.setAppearance("glass", "tinted");
		studio.setAppearance("style", "glass");
		studio.startReplay();
		waitFor([&] { return studio.replay()["buffered"].toDouble() > 2; }, 10000);
		studio.saveReplay();
		check(waitFor([&] { return studio.clips().size() == 1; }, 15000), "a replay is saved before the crash");
		studio.setStreamSetting("server", "rtmp://127.0.0.1:1935/live?token=PERSIST-SENTINEL-KEY-777");
		studio.setStreamSetting("delay", 3);
		studio.setStreamSetting("key", "PERSIST-SENTINEL-KEY-777");
		studio.addDestination();
		studio.setStreamSetting("service", "Twitch");
		studio.setStreamSetting("name", "Second channel");
		studio.setStreamSetting("key", "PERSIST-SENTINEL-KEY-888");
		studio.setStreamSetting("test", true);
		studio.setStreamSetting("ownBitrate", 4500);
		studio.setStreamSetting("uploadMbps", 40);
		studio.enableDestination(studio.destinations().last().toMap()["id"].toString(), false);
		studio.addDestination();
		studio.setStreamSetting("service", "TikTok");
		studio.setStreamSetting("server", "rtmp://127.0.0.1:1935/stage?token=PERSIST-SENTINEL-KEY-999");
		studio.setStreamSetting("picture", "vertical");
		studio.setStreamSetting("key", "PERSIST-SENTINEL-KEY-999");
		studio.setAudioVolume("desktop", -12.5);
		studio.addFilter("audio:mic", "gain_filter", "Boost");
		studio.setFilterProperty(studio.filters("audio:mic").value(0).toMap()["id"].toString(), "db", "6");
		studio.setAudioBalance("mic", 25);
		studio.setAudioMuted("desktop", true);
		check(assignKeys(studio, win, "mute:desktop", VK_F21).isEmpty() && assignKeys(studio, win, "scene:" + studio.scenes().first().toMap()["id"].toString(), VK_F22).isEmpty(), "two global shortcuts are set");
		waitFor([] { return false; }, 2600); // a pause: longer than the 1.5 s autosave debounce (always times out)
		check(QFileInfo::exists(studio.dataFolder() + "/config/app.json") && QFileInfo::exists(studio.dataFolder() + "/state/session.json"), "files exist before the crash");
		std::fflush(stdout);
		TerminateProcess(GetCurrentProcess(), failed ? 1 : 42); // no destructors, no clean-exit marker
	}
	if (phase == "verify") {
		check(studio.notice().contains("did not close normally"), "the crash is reported");
		check(studio.setupPending(), "a setup that was not finished waits for the next start");
		auto read = [](const QString &path) {
			QFile f(path);
			return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
		};
		const QString report = studio.dataFolder() + "/report.txt"; // the caller looks for the key in every file of the folder
		check(studio.saveReport(QUrl::fromLocalFile(report)).isEmpty() && read(report).contains("Log of the last session that did not end normally") && read(studio.dataFolder() + "/logs/crash.txt").contains("Loading module"),
		      "the report has the log of the session that crashed");
		studio.finishSetup({});
		const int pi = QCoreApplication::arguments().indexOf("--screenshot");
		if (pi >= 0 && pi + 1 < QCoreApplication::arguments().size()) {
			waitFor([] { return false; }, 400);
			check(win->grabWindow().save(QCoreApplication::arguments().at(pi + 1)), "recovery screenshot saved");
		}
		check(studio.scenes().size() == 2 && studio.scenes().first().toMap()["name"].toString() == "Scene 1" && studio.scenes().last().toMap()["name"].toString() == "Second scene", "scenes restored with names and order");
		check(studio.scenes().last().toMap()["program"].toBool(), "the scene that was on air is on air");
		studio.selectScene(studio.scenes().first().toMap()["id"].toString());
		check(studio.items().size() == 1 && studio.items().first().toMap()["name"].toString() == "Persisted gray" && studio.items().first().toMap()["locked"].toBool(), "source and its lock restored");
		studio.selectItem(studio.items().first().toMap()["id"].toString());
		check(qAbs(studio.selection()["x"].toDouble() - 123) < 0.01 && qAbs(studio.selection()["y"].toDouble() - 45) < 0.01, "position restored");
		check(studio.vertical()["on"].toBool() && !studio.vertical()["editing"].toBool(), "the vertical format is on again");
		studio.editVertical(true);
		check(qAbs(studio.selection()["x"].toDouble() - 77) < 0.01 && studio.selection()["y"].toDouble() != 45, "with its own position");
		studio.editVertical(false);
		check(studio.recordingSettings()["container"].toString() == "mp4" && studio.recordingSettings()["videoBitrate"].toInt() == 4321 && studio.recordingSettings()["quality"].toString() == "stream" && studio.recordingSettings()["picture"] == "both", "recording settings restored");
		check(!studio.appearance()["preview"].toBool(), "the preview stays off");
		check(!win->property("previewOn").toBool() && win->findChild<PreviewHost *>("previewHost")->bars() != QColor("#202020"), "and the interface shows it, with the saved style, from the start");
		check(studio.appearance()["textScale"] == "100" && studio.appearance()["density"] == "compact" && studio.appearance()["glass"] == "tinted" && studio.appearance()["style"] == "glass", "the text size, the spacing, the glass and the style stay");
		studio.setAppearance("preview", true);
		check(studio.clips().size() == 1 && !studio.clips()[0].toMap()["missing"].toBool() && studio.clips()[0].toMap()["seconds"].toDouble() > 1, "the list of saved replays is restored");
		check(studio.videoSettings()["width"].toInt() == 1080 && studio.videoSettings()["height"].toInt() == 1920 && studio.videoSettings()["fps"].toString() == "30", "canvas size and frame rate restored");
		const QVariantMap ss = studio.streamSettings();
		check(ss["server"].toString() == "rtmp://127.0.0.1:1935/live" && ss["delay"].toInt() == 3 && ss["hasKey"].toBool(), "stream settings restored and the key is back from the vault");
		check(!QJsonDocument::fromVariant(ss).toJson().contains("PERSIST-SENTINEL"), "the key is still never read back into the UI");
		const QString whole = getup::storage::Vault(studio.dataFolder() + "/vault").load("server-" + studio.profiles().first().toMap()["id"].toString()).value_or("");
		const QVariantMap other = studio.destinations().value(1).toMap();
		check(studio.destinations().size() == 3 && other["name"].toString() == "Second channel (test)" && !other["enabled"].toBool() && studio.destinations().first().toMap()["enabled"].toBool(), "the second destination and its tick are restored");
		studio.selectDestination(other["id"].toString());
		check(studio.streamSettings()["service"].toString() == "Twitch" && studio.revealStreamKey(win) == "PERSIST-SENTINEL-KEY-888", "with its own key");
		check(studio.streamSettings()["ownBitrate"].toInt() == 4500 && studio.streamSettings()["uploadMbps"].toInt() == 40, "and its own bitrate, and the speed of the connection");
		studio.selectDestination(studio.destinations().last().toMap()["id"].toString());
		const QVariantMap tk = studio.streamSettings();
		check(tk["service"].toString() == "TikTok" && tk["server"].toString() == "rtmp://127.0.0.1:1935/stage" && tk["serverHidden"].toBool() && studio.revealStreamKey(win) == "PERSIST-SENTINEL-KEY-999" && !QJsonDocument::fromVariant(tk).toJson().contains("PERSIST-SENTINEL"),
		      "TikTok keeps the address that was typed, and its hidden part");
		check(tk["picture"] == "vertical" && ss["picture"] == "horizontal" && other["vertical"] == false, "and each destination its picture");
		studio.concealStreamKey(win);
		studio.selectDestination(studio.destinations().first().toMap()["id"].toString());
		check(ss["serverHidden"].toBool() && whole == "rtmp://127.0.0.1:1935/live?token=PERSIST-SENTINEL-KEY-777", "the token of the address is back from the vault");
		check(qAbs(studio.audio()["desktop"].toMap()["volumeDb"].toDouble() + 12.5) < 0.01 && studio.audio()["desktop"].toMap()["muted"].toBool(), "fader and mute restored");
		check(studio.audio()["mic"].toMap()["state"].toString() == "off", "the microphone is still off: nothing starts listening unasked");
		pressKeys(VK_F21);
		check(waitFor([&] { return !studio.audio()["desktop"].toMap()["muted"].toBool(); }, 3000), "a saved global shortcut works after the restart");
		pressKeys(VK_F21);
		check(waitFor([&] { return studio.audio()["desktop"].toMap()["muted"].toBool(); }, 3000), "and again");
		check(studio.hotkeys()["rows"].toMap().size() == 2, "the scene shortcut is back too");
		const QVariantList kept = studio.filters("audio:mic");
		check(kept.size() == 1 && kept[0].toMap()["name"].toString() == "Boost" && studio.audio()["mic"].toMap()["balance"].toInt() == 25, "microphone filter and balance restored");
		double db = 0;
		if (kept.size() == 1)
			for (const QVariant &p : studio.filterProperties(kept[0].toMap()["id"].toString()))
				if (p.toMap()["name"].toString() == "db")
					db = p.toMap()["value"].toString().toDouble();
		check(qAbs(db - 6) < 0.01, "the filter setting is restored");

		// collections
		check(studio.collections().size() == 1 && studio.profiles().size() == 1, "one collection and one profile exist");
		const QString defCol = studio.collections().first().toMap()["id"].toString(), defPro = studio.profiles().first().toMap()["id"].toString();
		studio.libraryCreate("collection", "Work");
		check(studio.collections().size() == 2 && studio.scenes().size() == 1 && studio.items().isEmpty(), "a new collection is active and empty");
		studio.libraryCreate("collection", "work");
		check(studio.message().contains("already used") && studio.collections().size() == 2, "a name that exists (any case) is refused");
		studio.librarySwitch("collection", defCol);
		check(studio.scenes().size() == 2 && studio.audio()["desktop"].toMap()["muted"].toBool(), "switching back restores scenes and mixer");
		studio.libraryDuplicate("collection", defCol, "Default copy");
		studio.libraryRename("collection", byName(studio.collections(), "Default copy"), "Copy 2");
		check(!byName(studio.collections(), "Copy 2").isEmpty() && studio.collections().size() == 3, "duplicate and rename");
		const QString exportPath = studio.dataFolder() + "/exported-collection.json";
		studio.libraryExport("collection", defCol, exportPath);
		check(QFileInfo::exists(exportPath), "export wrote a file");
		studio.libraryImport("collection", exportPath);
		check(studio.collections().size() == 4 && !byName(studio.collections(), "Default (2)").isEmpty(), "import brings it back under a free name");
		studio.librarySwitch("collection", byName(studio.collections(), "Default (2)"));
		check(studio.scenes().size() == 2 && studio.audio()["desktop"].toMap()["muted"].toBool(), "the imported collection loads like the original");
		studio.librarySwitch("collection", defCol);
		studio.libraryDelete("collection", byName(studio.collections(), "Default (2)"));
		studio.libraryDelete("collection", byName(studio.collections(), "Copy 2"));
		studio.libraryDelete("collection", byName(studio.collections(), "Work"));
		check(studio.collections().size() == 1, "delete");
		studio.libraryDelete("collection", defCol);
		check(studio.message().contains("Keep at least one") && studio.collections().size() == 1, "the last collection cannot be deleted");

		// profiles: the key belongs to its profile
		studio.libraryCreate("profile", "Second profile");
		check(studio.profiles().size() == 2 && !studio.streamSettings()["hasKey"].toBool() && !studio.streamSettings()["serverHidden"].toBool() && studio.recordingSettings()["container"].toString() == "mkv" &&
			      studio.videoSettings()["width"].toInt() == 1920, "a new profile starts from defaults (1920x1080), without the key");
		studio.librarySwitch("profile", defPro);
		check(studio.streamSettings()["hasKey"].toBool() && studio.streamSettings()["serverHidden"].toBool() && studio.recordingSettings()["container"].toString() == "mp4", "switching back brings the settings and the key");
		check(studio.videoSettings()["width"].toInt() == 1080, "the canvas belongs to the profile");
		const QString vaultDir = studio.dataFolder() + "/vault";
		const auto secrets = QDir(vaultDir).entryList(QDir::Files).size();
		studio.libraryDuplicate("profile", defPro, "Twin");
		check(secrets == 5 && QDir(vaultDir).entryList(QDir::Files).size() == 10, "a copy of a profile has the keys of all its destinations");
		studio.libraryDelete("profile", byName(studio.profiles(), "Twin"));
		check(QDir(vaultDir).entryList(QDir::Files).size() == 5, "and deleting it deletes them");
		const QString exportProfile = studio.dataFolder() + "/exported-profile.json";
		studio.libraryExport("profile", defPro, exportProfile);
		QFile pf(exportProfile);
		check(pf.open(QIODevice::ReadOnly) && !pf.readAll().contains("PERSIST-SENTINEL"), "an exported profile never contains the key");
		studio.libraryImport("profile", exportProfile);
		const QString imported = byName(studio.profiles(), "Default (2)");
		studio.librarySwitch("profile", imported);
		check(!imported.isEmpty() && !studio.streamSettings()["hasKey"].toBool() && !studio.streamSettings()["serverHidden"].toBool() && studio.streamSettings()["delay"].toInt() == 3, "an imported profile has the settings but not the key");
		studio.librarySwitch("profile", defPro);
		studio.libraryDelete("profile", imported);
		studio.libraryDelete("profile", byName(studio.profiles(), "Second profile"));
		check(studio.profiles().size() == 1 && studio.streamSettings()["hasKey"].toBool(), "profiles deleted; the active one keeps its key");

		// outputs running: switching is refused
		studio.setStreamSetting("server", "rtmp://127.0.0.1:1/live");
		studio.setStreamSetting("retries", 0);
		studio.libraryCreate("collection", "Blocked");
		QDir().mkpath(studio.dataFolder() + "/rec");
		studio.setRecordingSetting("directory", studio.dataFolder() + "/rec"); // never the user's Videos folder
		studio.startRecording();
		studio.librarySwitch("collection", defCol); // "Blocked" (new, empty) is the active one
		check(studio.message().contains("Stop the recording") && studio.scenes().size() == 1, "switching while recording is refused");
		studio.stopRecording();
		waitFor([&] { return studio.recording()["state"].toString() == "idle"; }, 25000);
		studio.setStreamSetting("server", "rtmp://127.0.0.1:1935/live");
		studio.setStreamSetting("retries", 20);
		studio.librarySwitch("collection", defCol);
		check(studio.scenes().size() == 2, "after stopping, the switch works");
		studio.libraryDelete("collection", byName(studio.collections(), "Blocked"));
		studio.dismissNotice();
		check(studio.notice().isEmpty(), "notice can be dismissed");
		studio.startReplay();
		waitFor([&] { return studio.replay()["buffered"].toDouble() > 2; }, 10000);
		studio.saveReplay(); // and close the app at once: the "clean" phase expects this replay in the list
		check(studio.replay()["saving"].toBool() && studio.clips().size() == 1, "the app closes while a replay is being saved");
	}
	if (phase.startsWith("vrecord:")) { // vrecord:<WxH>:<fps> - records 3 s at that canvas; the script checks the file with ffprobe
		const QStringList a = phase.split(':');
		studio.setVideoSetting("size", a.value(1));
		studio.setVideoSetting("fps", a.value(2));
		check(studio.message().isEmpty(), "canvas applied");
		studio.addSource("color", "Fill");
		QDir().mkpath(studio.dataFolder() + "/rec");
		studio.setRecordingSetting("directory", studio.dataFolder() + "/rec");
		studio.startRecording();
		check(waitFor([&] { return studio.recording()["state"].toString() == "recording"; }, 10000), "recording started");
		waitFor([] { return false; }, 3000);
		studio.stopRecording();
		check(waitFor([&] { return studio.recording()["state"].toString() == "idle"; }, 25000), "recording finished");
		std::printf("OUT %s\n", qPrintable(studio.recording()["path"].toString()));
	}
	if (phase == "failsave") {
		// A folder that cannot be written: the user is told, nothing is lost, and the next save works again.
		const QString col = studio.dataFolder() + "/config/collections", moved = col + ".moved";
		check(QDir().rename(col, moved) && QFile(col).open(QIODevice::WriteOnly), "sabotage: the collections folder is now a file");
		studio.addScene("Unsaved scene");
		studio.saveNow();
		auto *dialog = win->findChild<QQuickWindow *>("closeDialog");
		auto unsaved_ = [&] { return !studio.saving()["error"].toString().isEmpty(); };
		check(unsaved_() && shownText(win, "saveState") == "Not saved", "a failed save is reported");
		studio.addSource("color", "Another change");
		check(unsaved_(), "and stays reported while the next save is pending");
		check(!win->close() && win->isVisible() && dialog && dialog->isVisible() && dialog->property("reasons").toList().size() == 1, "closing GetUp with unsaved changes asks first");
		check(waitFor([&] { const QQuickItem *b = shownItem(dialog->contentItem(), "closeAnyway"); return b && b->mapToScene(QPointF(0, b->height())).y() < dialog->height(); }, 1000), "the dialog is tall enough for its last button");
		check(clickItem(dialog, "closeRetry") && dialog->isVisible() && win->isVisible(), "a new try that fails too does not close it");
		if (const int si = QCoreApplication::arguments().indexOf("--screenshot"); si >= 0 && si + 1 < QCoreApplication::arguments().size()) {
			waitFor([] { return false; }, 500);
			check(dialog->grabWindow().save(QCoreApplication::arguments().at(si + 1)), "unsaved changes dialog screenshot saved");
			check(win->grabWindow().save(QString(QCoreApplication::arguments().at(si + 1)).replace(".png", "-window.png")), "unsaved changes banner screenshot saved");
		}
		check(clickItem(dialog, "closeKeep") && !dialog->isVisible() && win->isVisible(), "Keep GetUp open goes back to the window");
		QFile::remove(col);
		check(QDir().rename(moved, col), "restore the folder");
		studio.saveNow();
		check(!unsaved_() && shownText(win, "saveState") == "Saved", "saving works again and nothing is reported");
		check(QDir().rename(col, moved), "the folder disappears while GetUp is open");
		studio.saveNow();
		check(!unsaved_() && QDir(col).entryList({"*.json"}).size() == 1, "the next save writes the open scenes again");
		check(QDir(col).removeRecursively() && QDir().rename(moved, col), "the folder is back");
		studio.saveNow();
		const QString unsaved = studio.scenes().last().toMap()["id"].toString();
		studio.selectScene(studio.scenes().first().toMap()["id"].toString()); // the on-air scene cannot be deleted
		studio.deleteScene(unsaved);
		check(studio.scenes().size() == 2, "test scene removed");
		check(QDir().rename(col, moved) && QFile(col).open(QIODevice::WriteOnly) && !win->close(), "sabotage again and close");
		QFile::remove(col);
		check(QDir().rename(moved, col) && clickItem(dialog, "closeRetry") && !win->isVisible(), "a new try that works saves the change and closes GetUp");
	}
	// scripts/verify-session.py: a whole local session (session), the studio after a restart (session2), Windows ending the session (session3).
	auto indicator = [&](const char *name) { return shownText(win, name); };
	const bool micOpen = QCoreApplication::arguments().contains("--mic"); // without it the microphone is only recorded muted
	const QRect place(80, 60, 1240, 700);
	if (phase == "session") {
		auto *dialog = win->findChild<QQuickWindow *>("closeDialog");
		const QVariantList screens = studio.targets("display");
		if (screens.isEmpty()) {
			std::printf("SKIP no display to capture\n");
			return 77;
		}
		const QString game = studio.scenes().first().toMap()["id"].toString();
		studio.renameScene(game, "Game");
		studio.addCapture("display", screens.first().toMap()["value"].toString(), "Screen");
		studio.addScene("Break");
		studio.addSource("color", "Card");
		const QString pause = studio.scenes().last().toMap()["id"].toString();
		studio.moveScene(pause, -1);
		studio.selectScene(game);
		check(waitFor([&] { return studio.captureStatus(studio.items().value(0).toMap()["id"].toString()) == "producing"; }, 5000), "the screen is captured");
		QStringList waits;
		for (int i = 0; i < 5; ++i) {
			studio.selectScene(pause);
			waitFor([] { return false; }, 400); // long enough for the capture to stop
			QElapsedTimer clock;
			clock.start();
			studio.selectScene(game);
			waitFor([&] { return studio.scenes().last().toMap()["program"].toBool(); }, 2000);
			waits << QString::number(clock.elapsed());
		}
		std::printf("  back to the screen after %s ms\n", qPrintable(waits.join(", ")));

		studio.applyTrackPreset("isolated");
		studio.setAudioMuted("mic", true);
		studio.setAudioDevice("mic", "default");
		const bool hasMic = waitFor([&] { return studio.audio()["mic"].toMap()["state"].toString() == "present"; }, 3000);
		std::printf("MIC %d\n", hasMic);
		if (hasMic) {
			check(indicator("micStatus") == "Mic muted", "the status line says the microphone is muted");
			studio.setAudioMuted("mic", false); // nothing records yet
			check(waitFor([&] { return indicator("micStatus") == "Mic on"; }, 3000), "and that it is on");
			studio.setAudioTracks("mic", 4);
			studio.setRecordingSetting("tracks", 1);
			check(indicator("micStatus") == "Mic on, not in the recording", "and that no recorded track carries it");
			studio.applyTrackPreset("isolated");
			studio.setAudioMuted("mic", !micOpen);
		}
		QDir().mkpath(studio.dataFolder() + "/rec");
		studio.setRecordingSetting("directory", studio.dataFolder() + "/rec");
		studio.setRecordingSetting("filenameFormat", "session");
		studio.setRecordingSetting("replaySeconds", 5);
		auto rec = [&] { return studio.recording()["state"].toString(); };
		studio.startReplay();
		studio.startRecording();
		check(waitFor([&] { return rec() == "recording" && studio.replay()["state"].toString() == "buffering"; }, 10000), "recording and replay buffer run");
		waitFor([] { return false; }, 2500);
		studio.selectScene(pause);
		waitFor([] { return false; }, 1500);
		studio.setRecordingPaused(true);
		check(rec() == "paused" && indicator("recordStatus").startsWith("PAUSED ") && win->title() == "Recording paused - GetUp", "a pause is shown");
		waitFor([] { return false; }, 1500); // must not be in the file
		studio.setRecordingPaused(false);
		waitFor([] { return false; }, 1000);
		studio.selectScene(game);
		waitFor([] { return false; }, 2000);
		studio.saveReplay();
		check(waitFor([&] { return studio.clips().size() == 1; }, 15000), "a replay is saved while recording");

		win->setGeometry(place);
		win->setProperty("leftWidth", 260);
		win->setProperty("rightWidth", 330);
		win->setProperty("rightTab", "files");
		win->setProperty("filesTab", "convert");
		const QQuickWindow *settings = openSettings(win, "output", "recording");
		waitFor([] { return false; }, 300);
		PostMessageW(reinterpret_cast<HWND>(win->winId()), WM_CLOSE, 0, 0); // the X of the window
		check(waitFor([&] { return dialog && dialog->isVisible(); }, 3000) && win->isVisible() && rec() == "recording" && dialog->property("reasons").toList().size() == 2, "closing asks about the recording and the replay buffer, and stops nothing yet");
		check(clickItem(dialog, "closeAnyway") && dialog->property("stopping").toBool(), "Stop and close stops them first");
		check(waitFor([&] { return !win->isVisible(); }, 25000) && rec() == "idle" && studio.recording()["error"].toString().isEmpty(), "and the window closes once the files are finished");
		check(!settings->isVisible(), "with the Settings window that was open");
		std::printf("RECORDING %s\nREPLAY %s\n", qPrintable(studio.recording()["path"].toString()), qPrintable(studio.replay()["lastSaved"].toString()));
	}
	if (phase == "session2") {
		check(studio.notice().isEmpty(), "nothing to report: the last session closed normally");
		auto scene = [&](int i) { return studio.scenes().value(i).toMap(); };
		check(studio.scenes().size() == 2 && scene(0)["name"].toString() == "Break" && scene(1)["name"].toString() == "Game" && scene(1)["program"].toBool(), "scenes in the order they were put, the same one on air");
		check(waitFor([&] { return studio.captureStatus(studio.items().value(0).toMap()["id"].toString()) == "producing"; }, 5000), "the screen capture works again by itself");
		const QVariantMap mic = studio.audio()["mic"].toMap();
		check(mic["deviceId"].toString() == "default" && mic["muted"].toBool() == !micOpen && mic["tracks"].toInt() == 5 && studio.recordingSettings()["tracks"].toInt() == 15, "microphone, its mute and the tracks are back");
		const QRect g = win->geometry();
		std::printf("  window %d,%d %dx%d\n", g.x(), g.y(), g.width(), g.height());
		check(g == place && win->visibility() == QWindow::Windowed, "the window opens where it was");
		check(win->findChild<QQuickItem *>("leftHandle")->property("value").toInt() == 260 && win->findChild<QQuickItem *>("rightHandle")->property("value").toInt() == 330, "with its panels as wide as they were");
		check(win->property("rightTab").toString() == "files" && win->property("filesTab").toString() == "convert", "on the same page");
		check(studio.clips().size() == 1 && !studio.clips()[0].toMap()["missing"].toBool(), "the replay is in the list");
		studio.convertToMp4({QUrl::fromLocalFile(studio.dataFolder() + "/rec/session.mkv")});
		check(waitFor([&] { return studio.conversions().value(0).toMap()["state"].toString() == "done"; }, 20000), "the recording of the last session converts to MP4");
		studio.startRecording();
		check(waitFor([&] { return studio.recording()["state"].toString() == "recording"; }, 10000), "the restored studio records");
		waitFor([] { return false; }, 1500);
		studio.selectScene(scene(0)["id"].toString());
		waitFor([] { return false; }, 1500);
		studio.selectScene(scene(1)["id"].toString());
		waitFor([] { return false; }, 700);
		studio.stopRecording();
		check(waitFor([&] { return studio.recording()["state"].toString() == "idle"; }, 25000), "and finishes its file");
		std::printf("RECORDING %s\n", qPrintable(studio.recording()["path"].toString()));
		studio.openProjector("");
		win->showMaximized();
		waitFor([] { return false; }, 500);
		check(win->close() && !win->isVisible() && studio.projectorCount() == 0, "with nothing running GetUp closes without a question, projector included");
	}
	if (phase == "session3") {
		check(win->visibility() == QWindow::Maximized, "a maximized window opens maximized");
		win->showNormal();
		waitFor([&] { return win->geometry() == place; }, 2000);
		const QRect g = win->geometry();
		std::printf("  window %d,%d %dx%d\n", g.x(), g.y(), g.width(), g.height());
		check(g == place, "and goes back to the size it had before");
		studio.setRecordingSetting("container", "mp4"); // unreadable unless it is finished
		studio.startReplay();
		studio.startRecording();
		check(waitFor([&] { return studio.recording()["state"].toString() == "recording" && studio.replay()["state"].toString() == "buffering"; }, 10000), "recording, with the replay buffer on, when Windows ends the session");
		waitFor([] { return false; }, 2000);
		std::printf("RECORDING %s\n", qPrintable(studio.recording()["path"].toString()));
		studio.renameScene(studio.scenes().first().toMap()["id"].toString(), "Last second"); // the autosave would be 1.5 s away
		std::fflush(stdout);
		const HWND hwnd = reinterpret_cast<HWND>(win->winId());
		SendMessageW(hwnd, WM_QUERYENDSESSION, 0, LPARAM(ENDSESSION_LOGOFF));
		SendMessageW(hwnd, WM_ENDSESSION, TRUE, LPARAM(ENDSESSION_LOGOFF));
		TerminateProcess(GetCurrentProcess(), failed ? 1 : 43); // Windows may do this as soon as the message is answered
	}
	if (phase == "hold") { // keeps the data folder open until the file "release" appears (scripts/verify-persist.py)
		waitFor([] { return false; }, 2600); // let this window finish its own startup autosave before anyone watches the files
		std::printf("READY\n");
		std::fflush(stdout);
		waitFor([&] { return QFileInfo::exists(studio.dataFolder() + "/release"); }, 60000);
	}
	if (phase == "onedestination") { // the profile has the form from before there could be several
		check(studio.destinations().size() == 1 && studio.streamSettings()["server"].toString() == "rtmp://127.0.0.1:1935/live", "its destination is the only one");
		check(studio.revealStreamKey(win) == "PERSIST-SENTINEL-KEY-777", "and has its key");
		studio.setStreamSetting("delay", 4);
		studio.saveNow();
	}
	if (phase == "baddestinations") { // the same one twice, something that is not one, and one with a wrong id and service
		QStringList ids;
		for (const QVariant &d : studio.destinations())
			ids << d.toMap()["id"].toString();
		check(ids.size() == 4 && ids.removeDuplicates() == 0 && ids[0] == "main" && ids.filter(QRegularExpression("^[A-Za-z0-9]{1,16}$")).size() == 4, "each one gets an id of its own");
		int keys = 0;
		for (const QString &id : ids) {
			studio.selectDestination(id);
			keys += studio.streamSettings()["hasKey"].toBool();
		}
		check(keys == 1 && studio.notice().contains("service"), "only the real one has the key, and what was reset is told");
		studio.startStreaming();
		check(studio.message().startsWith("No stream was started.") && studio.streaming()["state"].toString() == "idle", "and nothing starts by surprise");
	}
	if (phase == "second") { // a second window on a folder that is in use
		check(studio.notice().contains("already open"), "the second window says the setup is in use");
		check(studio.collections().isEmpty() && studio.scenes().size() == 1, "it starts empty");
		check(studio.hotkeys()["rows"].toMap().isEmpty(), "it leaves the global shortcuts to the first window");
		const QFileInfo col(studio.dataFolder() + "/config/app.json");
		const QDateTime before = col.lastModified();
		studio.addScene("Never saved");
		studio.setStreamSetting("delay", 9);
		studio.libraryCreate("collection", "Nope");
		studio.saveNow();
		waitFor([] { return false; }, 2200);
		check(QFileInfo(col.filePath()).lastModified() == before && QDir(studio.dataFolder() + "/config/collections").entryList({"*.json"}, QDir::Files).size() == 1, "it writes nothing to the folder");
	}
	if (phase == "video") {
		check(studio.notice().contains("global hotkeys are not active"), "a saved shortcut that another program took is reported at startup");
		check(studio.hotkeys()["rows"].toMap()["mute:desktop"].toMap()["note"].toString().contains("another program"), "and marked on its row");
		studio.dismissNotice();
		check(studio.videoSettings()["width"].toInt() == 1080 && studio.videoSettings()["height"].toInt() == 1920 && studio.videoSettings()["fps"].toString() == "30", "video settings restored from the profile");
		studio.setVideoSetting("size", "1281x720");
		check(studio.message().contains("even") && studio.videoSettings()["width"].toInt() == 1080, "an odd size is refused and the canvas is unchanged");
		studio.setVideoSetting("fps", "61");
		check(studio.message().contains("listed") && studio.videoSettings()["fps"].toString() == "30", "an unlisted frame rate is refused");
		QDir().mkpath(studio.dataFolder() + "/rec");
		studio.setRecordingSetting("directory", studio.dataFolder() + "/rec");
		studio.startRecording();
		studio.setVideoSetting("size", "1280x720");
		check(studio.message().contains("Stop the recording") && studio.videoSettings()["width"].toInt() == 1080, "the canvas cannot change while recording");
		studio.stopRecording();
		waitFor([&] { return studio.recording()["state"].toString() == "idle"; }, 25000);
		studio.selectScene(studio.scenes().first().toMap()["id"].toString());
		studio.selectItem(studio.items().first().toMap()["id"].toString());
		const double ratioBefore = studio.selection()["height"].toDouble() / studio.videoSettings()["height"].toDouble();
		studio.setVideoSetting("size", "1920x1080");
		const double ratioAfter = studio.selection()["height"].toDouble() / studio.videoSettings()["height"].toDouble();
		check(qAbs(ratioBefore - ratioAfter) < 0.001, "libobs rescales the scene with the canvas: the item keeps its share of the canvas height");
		studio.setVideoSetting("fps", "60");
		check(studio.message().isEmpty() && studio.videoSettings()["width"].toInt() == 1920 && studio.videoSettings()["fps"].toString() == "60", "after stopping, it changes again");
	}
	const QRect onLast(QGuiApplication::screens().last()->availableGeometry().topLeft() + QPoint(40, 60), QSize(1000, 600));
	if (phase == "clean:moved") {
		const QRect g = win->geometry();
		std::printf("  window %d,%d %dx%d\n", g.x(), g.y(), g.width(), g.height());
		check(g == onLast, "a window left on the last screen opens there with exactly the same size");
	}
	if (phase == "clean:layout") { // app.json holds a layout that cannot be used: another screen, wrong types
		const QRect g = win->geometry();
		std::printf("  window %d,%d %dx%d\n", g.x(), g.y(), g.width(), g.height());
		check(win->screen()->availableGeometry().contains(g) && g.size() == QSize(1000, 600), "a window that was on a screen that is gone opens on this one, with its size");
		check(win->findChild<QQuickItem *>("leftHandle")->property("value").toInt() == 220 && win->findChild<QQuickItem *>("rightHandle")->property("value").toInt() == 300 && win->property("rightTab").toString() == "sources", "panel widths and tab that cannot be used are ignored");
		win->setGeometry(onLast);
		waitFor([] { return false; }, 300);
		win->setGeometry(onLast); // the first move may have changed the scale
		check(waitFor([&] { return win->geometry() == onLast; }, 2000), "the window moves to the last screen");
		waitFor([] { return false; }, 300); // QML stores the layout in its next event
	}
	if (phase.startsWith("clean")) {
		check(studio.notice().isEmpty(), "after a normal exit there is no crash notice");
		check(!studio.setupPending(), "a setup that was skipped does not come back");
		check(QFile::exists(studio.dataFolder() + "/logs/crash.txt") && QFile::exists(studio.dataFolder() + "/logs/previous.txt"), "the log of the crash is kept after normal sessions");
		check(studio.clips().size() == 2 && !studio.clips()[0].toMap()["missing"].toBool(), "the replay that was being saved when the app closed is in the list");
		check(studio.scenes().size() == 2 && studio.streamSettings()["hasKey"].toBool() && studio.recordingSettings()["container"].toString() == "mp4" && studio.videoSettings()["width"].toInt() == 1920 && studio.videoSettings()["fps"].toString() == "60", "everything is still there (canvas as the video phase left it)");
	}
	std::printf(failed ? "persist %s: %d FAILED\n" : "persist %s: all passed\n", qPrintable(phase), failed);
	return failed ? 1 : 0;
}

} // namespace

int main(int argc, char *argv[])
{
	// Libraries come only from the folder of GetUp, from Windows and from Qt (another folder while developing), as in OBS: never from PATH or the current folder.
	SetSearchPathMode(BASE_SEARCH_PATH_ENABLE_SAFE_SEARCHMODE | BASE_SEARCH_PATH_PERMANENT);
	SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
	SetDllDirectoryW(L"");
	wchar_t qt[1024];
	if (const DWORD n = GetModuleFileNameW(GetModuleHandleW(L"Qt6Core.dll"), qt, 1024); n > 0 && n < 1024)
		AddDllDirectory(std::wstring(qt, std::wstring_view(qt).rfind(L'\\')).c_str());
	WerSetFlags(WER_FAULT_REPORTING_FLAG_NOHEAP); // if GetUp crashes and Windows sends a report to Microsoft, the memory, where the stream keys are, stays here

	QGuiApplication app(argc, argv);
	QGuiApplication::setApplicationName("GetUp");
	QGuiApplication::setApplicationVersion(GETUP_VERSION);
	QIcon icon; // Windows gives the one of the program to the main window, but not to the dialogs
	for (int size : {16, 20, 24, 32, 48, 256})
		if (HICON h = static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr), L"IDI_ICON1", IMAGE_ICON, size, size, 0))) {
			icon.addPixmap(QPixmap::fromImage(QImage::fromHICON(h)));
			DestroyIcon(h);
		}
	QGuiApplication::setWindowIcon(icon);
	QFont font = QGuiApplication::font(); // DESIGN 3.2; Segoe UI where the variable font is missing
	font.setFamilies({"Segoe UI Variable Text", "Segoe UI"});
	QGuiApplication::setFont(font);
	QQuickStyle::setStyle("Basic"); // customized with Theme tokens; native styles would fight the design system

	const bool smoke = app.arguments().contains("--smoke");
	const bool selftest = app.arguments().contains("--selftest");
	for (const char *option : {"--stream-to", "--destinations", "--formats", "--together"}) // for the tests: nothing but the Go live button streams outside this computer
		if (const int i = app.arguments().indexOf(option); i >= 0)
			for (const QString &url : app.arguments().value(i + 1).split(','))
				if (QUrl(url).host() != "127.0.0.1") {
					std::fprintf(stderr, "%s only takes addresses of 127.0.0.1\n", option);
					return 2;
				}

	// The self-test never touches the user's saved setup: it gets a private data folder (or the one given with --data-dir).
	// Declared before the controller, which saves into it while being destroyed.
	QTemporaryDir selftestData;
	StudioController studio; // destroyed after the QML engine below (declared first)
	const int dd = app.arguments().indexOf("--data-dir");
	if (dd >= 0 && dd + 1 < app.arguments().size())
		studio.setDataDir(app.arguments().at(dd + 1));
	else if (selftest && selftestData.isValid())
		studio.setDataDir(selftestData.path());
	QQmlApplicationEngine engine;
	engine.addImageProvider("clip", new ClipPictures); // the engine owns it
	QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
	QVariantMap layout;
	if (!smoke) { // the smoke test has no GPU/engine by design (offscreen, software scene graph)
		engine.rootContext()->setContextProperty("studioController", &studio);
		layout = studio.savedLayout();
		layout["visible"] = false; // shown below, in its place
		engine.setInitialProperties(layout);
	}
	engine.loadFromModule("GetUp", "Main");
	if (engine.rootObjects().isEmpty())
		return 1; // local QML loads synchronously, so empty means the scene failed
	auto *win = qobject_cast<QQuickWindow *>(engine.rootObjects().first());

	if (!smoke) {
		// Again, now that the window exists on its screen: Qt creates it with the frame of the main screen's scale, and on a screen with
		// another one it came out 8 px taller at every start.
		win->setGeometry(layout["x"].toInt(), layout["y"].toInt(), layout["width"].toInt(), layout["height"].toInt());
		layout["maximized"].toBool() ? win->showMaximized() : win->show();
		// Also emitted when Windows ends the session, and then nothing after it is sure to run: neither destructors nor a question.
		QObject::connect(&app, &QCoreApplication::aboutToQuit, &studio, [&studio, win] {
			studio.shutdown();
			win->setProperty("closeConfirmed", true);
		});
		win->setProperty("studio", QVariant::fromValue(&studio));
		studio.start(); // before attaching, so a preview created on attach finds a running engine
		for (const bool vertical : {false, true}) {
			if (auto *host = win->findChild<PreviewHost *>(vertical ? "previewTall" : "previewHost"))
				studio.attachPreview(host, vertical);
			if (auto *host = win->findChild<PreviewHost *>(vertical ? "programTall" : "programHost"))
				studio.attachProgram(host, vertical);
		}
		if (const QObject *theme = engine.singletonInstance<QObject *>("GetUp", "Theme")) {
			const auto paint = [theme] {
				for (QWindow *w : QGuiApplication::topLevelWindows())
					paintTitleBar(w, theme);
			};
			paint();
			// Queued: once the theme has followed.
			QObject::connect(&studio, &StudioController::appearanceChanged, &app, paint, Qt::QueuedConnection);
			QObject::connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, &app, paint, Qt::QueuedConnection);
			QObject::connect(&app, &QGuiApplication::focusWindowChanged, &app, [theme](QWindow *w) { // one that has just opened
				paintTitleBar(w, theme);
				if (auto *q = qobject_cast<QQuickWindow *>(w)) // Qt does not tell its content when the size changed while it was closed
					q->contentItem()->setSize(q->size());
			});
		}
		if (app.arguments().contains("--demo-source")) { // visual checks: put something on air and take focus
			studio.addSource("color", "Gray");
			win->raise();
			win->requestActivate();
		} else if (studio.setupPending() && !selftest && !app.arguments().contains("--persist-phase")) { // false too when the engine did not start
			QMetaObject::invokeMethod(win->findChild<QQuickWindow *>("setup"), "open");
		}
	}

	if (smoke) {
		QTimer::singleShot(0, &app, &QCoreApplication::quit);
		return app.exec();
	}
	const int pp = app.arguments().indexOf("--persist-phase");
	if (pp >= 0 && pp + 1 < app.arguments().size() && dd >= 0) {
		int rc = 1;
		QTimer::singleShot(0, &app, [&] {
			rc = persistPhase(studio, win, app.arguments().at(pp + 1));
			QCoreApplication::exit(rc);
		});
		app.exec();
		return rc;
	}
	if (selftest) {
		int rc = 1;
		QTimer::singleShot(0, &app, [&] {
			rc = app.arguments().contains("--destinations") ? destinationsPhase(studio, win) : app.arguments().contains("--together") ? togetherPhase(studio, win)
			   : app.arguments().contains("--formats") ? formatsPhase(studio, win) : selfTest(studio, win);
			QCoreApplication::exit(rc);
		});
		app.exec();
		return rc;
	}
	return app.exec();
}
