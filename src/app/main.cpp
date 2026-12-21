#include "PreviewHost.h"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "StudioController.h"

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QFileInfo>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QRegularExpression>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>

#include <cstdio>
#include <functional>

namespace {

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

// --selftest: the real window, real engine and real native preview, driven through the same
// controller API the QML uses. Exit 0 pass, 1 fail, 77 no usable graphics (ctest SKIP).
int selfTest(StudioController &studio, QQuickWindow *win)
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
	check(waitFor([&] { return studio.previewDraws() > 10; }, 10000), "native preview draws frames inside the Qt window");
	std::printf("  preview active=%d draws=%llu message='%s'\n", studio.previewActive(), studio.previewDraws(), qPrintable(studio.message()));
	check(studio.scenes().size() == 1, "default scene exists");

	studio.addSource("color", "Gray");
	check(studio.items().size() == 1, "color source added to the on-air scene");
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
			win->setProperty("rightTab", "output");
			waitFor([] { return false; }, 400);
			check(win->grabWindow().save(QString(base).replace(".png", "-output.png")), "output tab screenshot saved");
		}
	}

	// Recording of the on-air scene through the same controller API as the Record button.
	{
		QTemporaryDir tmp;
		check(tmp.isValid(), "temp folder for the recording");
		check(!studio.videoEncoders().isEmpty() && !studio.audioEncoders().isEmpty(), "encoder lists are offered to the UI");
		studio.setRecordingSetting("directory", "C:\\getup-selftest-missing-folder");
		studio.startRecording();
		check(studio.recording()["state"].toString() == "idle" && studio.message().startsWith("The recording folder does not exist"), "missing folder refused with a reason");
		studio.setRecordingSetting("nonsense", 1);
		check(!studio.message().isEmpty(), "unknown recording setting refused");
		studio.setRecordingSetting("container", "avi");
		check(studio.recordingSettings()["container"].toString() == "mkv", "unknown container refused, setting unchanged");
		studio.setRecordingSetting("directory", QDir::toNativeSeparators(tmp.path()));
		studio.setRecordingSetting("filenameFormat", "selftest");
		studio.startRecording();
		check(studio.recording()["state"].toString() != "idle" && studio.message().isEmpty(), "recording starts");
		check(waitFor([&] { return studio.recording()["state"].toString() == "recording"; }, 8000), "reaches the recording state");
		studio.setRecordingSetting("container", "mp4");
		check(studio.recordingSettings()["container"].toString() == "mkv" && studio.message().startsWith("Stop the recording"), "settings locked while recording");
		check(waitFor([&] { return studio.recording()["seconds"].toDouble() > 1.5 && studio.recording()["bytes"].toULongLong() > 0; }, 8000), "timer and size advance");
		studio.stopRecording();
		check(waitFor([&] { return studio.recording()["state"].toString() == "idle"; }, 25000), "recording finalizes");
		const QString file = studio.recording()["path"].toString();
		check(QFileInfo(file).size() > 10000 && file.endsWith("selftest.mkv") && studio.recording()["error"].toString().isEmpty(), "file written and clean");
		std::printf("  recorded %s (%lld bytes)\n", qPrintable(file), QFileInfo(file).size());
	}

	// Audio mixer through the controller API the QML uses (P E2). Devices are the machine's real WASAPI endpoints.
	{
		check(studio.audioKeys() == QStringList({"desktop", "mic"}) && studio.audioError().isEmpty(), "mixer has desktop and mic strips");
		check(studio.audio()["desktop"].toMap()["state"].toString() == "present", "desktop audio captures the default output from the start");
		check(studio.audio()["mic"].toMap()["state"].toString() == "off", "microphone is off until the user chooses a device");
		check(waitFor([&] { return studio.audioLevels().contains("desktop"); }, 2000) && !studio.audioLevels().contains("mic"), "meters are published only for capturing strips");
		const QVariantList outputs = studio.audioDevices("desktop");
		check(!outputs.isEmpty() && outputs.first().toMap()["value"].toString() == "default", "device list comes from the module, default first");
		studio.setAudioVolume("desktop", -10);
		check(qAbs(studio.audio()["desktop"].toMap()["volumeDb"].toDouble() + 10) < 0.01 && studio.message().isEmpty(), "fader value reaches the engine");
		studio.setAudioMuted("desktop", true);
		check(studio.audio()["desktop"].toMap()["muted"].toBool(), "mute reaches the engine");
		studio.setAudioMuted("desktop", false);
		studio.setAudioVolume("desktop", 0);
		const QString ghost = "{0.0.1.00000000}.{00000000-0000-0000-0000-00000000dead}";
		studio.setAudioDevice("mic", ghost);
		check(studio.audio()["mic"].toMap()["state"].toString() == "missing" && studio.audio()["mic"].toMap()["deviceId"].toString() == ghost, "unknown mic device reported as missing, choice kept");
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
		studio.setStreamSetting("videoBitrate", "abc");
		check(studio.streamSettings()["videoBitrate"].toInt() == 6000 && !studio.message().isEmpty(), "invalid bitrate refused, value kept");
		studio.setStreamSetting("service", "Twitch");
		check(studio.streamSettings()["service"].toString() == "Twitch" && !studio.streamServers().isEmpty() &&
			      studio.streamSettings()["server"].toString() == studio.streamServers().first().toMap()["value"].toString(),
		      "choosing a preset lists its servers and picks the first");
		studio.setStreamSetting("service", "");
		check(studio.streamSettings()["server"].toString() == "http://example.com/live", "back to custom keeps the typed address");
		studio.setStreamSetting("key", "SELFTEST-KEY-123");
		check(studio.streamSettings()["hasKey"].toBool() && !QVariant(studio.streamSettings()).toString().contains("SELFTEST-KEY") &&
			      !studio.streamSettings().values().contains("SELFTEST-KEY-123"), "the key is never read back");
		const int sti = QCoreApplication::arguments().indexOf("--screenshot");
		if (sti >= 0 && sti + 1 < QCoreApplication::arguments().size()) {
			studio.setStreamSetting("service", "Twitch");
			win->setProperty("rightTab", "output");
			win->setProperty("outputTab", "stream");
			waitFor([] { return false; }, 400);
			check(win->grabWindow().save(QString(QCoreApplication::arguments().at(sti + 1)).replace(".png", "-stream.png")), "stream tab screenshot saved");
			studio.setStreamSetting("service", "");
		}
		studio.setStreamSetting("server", "rtmp://127.0.0.1:1/live");
		studio.setStreamSetting("retries", 0);
		studio.startStreaming();
		check(waitFor([&] { return studio.streaming()["state"].toString() == "idle" && !studio.streaming()["error"].toString().isEmpty(); }, 15000),
		      "a refused connection ends in Idle with an error");
		check(!studio.streaming()["error"].toString().contains("SELFTEST-KEY") && studio.message().contains("connect"), "the error is actionable and has no key");
		studio.setStreamSetting("key", "");
		check(!studio.streamSettings()["hasKey"].toBool(), "key cleared");

		// Optional end to end run for scripts/verify-stream.py: GetUp.exe --selftest --stream-to rtmp://127.0.0.1:P/live --stream-key K
		const QStringList args = QCoreApplication::arguments();
		const int to = args.indexOf("--stream-to"), kk = args.indexOf("--stream-key");
		if (to >= 0 && to + 1 < args.size() && kk >= 0 && kk + 1 < args.size()) {
			studio.setStreamSetting("server", args.at(to + 1));
			studio.setStreamSetting("key", args.at(kk + 1));
			studio.setStreamSetting("retries", 20);
			studio.startStreaming();
			check(waitFor([&] { return studio.streaming()["state"].toString() == "live"; }, 15000), "go live reaches Live");
			waitFor([] { return false; }, 3500);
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
			win->setProperty("managingLibrary", false);
			win->setProperty("rightTab", "output");
			win->setProperty("outputTab", "video");
			waitFor([] { return false; }, 400);
			check(win->grabWindow().save(QString(QCoreApplication::arguments().at(mi + 1)).replace(".png", "-video.png")), "video tab screenshot saved");
			win->setProperty("managingLibrary", true);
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
	const quint64 d0 = studio.previewDraws();
	win->resize(1000, 600);
	check(waitFor([&] { return studio.previewDraws() > d0 + 5; }, 5000), "preview keeps drawing after a resize");

	win->showMinimized();
	QCoreApplication::processEvents();
	QThread::msleep(300);
	const quint64 d1 = studio.previewDraws();
	QThread::msleep(300);
	check(studio.previewDraws() <= d1 + 1, "minimized window stops drawing the display");
	win->showNormal();
	check(waitFor([&] { return studio.previewDraws() > d1 + 5; }, 5000), "restore resumes drawing");
	check(studio.message().isEmpty() || studio.message().startsWith("Nothing"), "no engine error message left");
	std::printf(failed ? "selftest: %d FAILED\n" : "selftest: all passed\n", failed);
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
		studio.addScene("Second scene");
		studio.setRecordingSetting("container", "mp4");
		studio.setRecordingSetting("videoBitrate", 4321);
		studio.setStreamSetting("server", "rtmp://127.0.0.1:1935/live");
		studio.setStreamSetting("delay", 3);
		studio.setStreamSetting("key", "PERSIST-SENTINEL-KEY-777");
		studio.setAudioVolume("desktop", -12.5);
		studio.setAudioMuted("desktop", true);
		waitFor([] { return false; }, 2600); // a pause: longer than the 1.5 s autosave debounce (always times out)
		check(QFileInfo::exists(studio.dataFolder() + "/config/app.json") && QFileInfo::exists(studio.dataFolder() + "/state/session.json"), "files exist before the crash");
		std::fflush(stdout);
		TerminateProcess(GetCurrentProcess(), failed ? 1 : 42); // no destructors, no clean-exit marker
	}
	if (phase == "verify") {
		check(studio.notice().contains("did not close normally"), "the crash is reported");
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
		check(studio.recordingSettings()["container"].toString() == "mp4" && studio.recordingSettings()["videoBitrate"].toInt() == 4321, "recording settings restored");
		check(studio.videoSettings()["width"].toInt() == 1080 && studio.videoSettings()["height"].toInt() == 1920 && studio.videoSettings()["fps"].toString() == "30", "canvas size and frame rate restored");
		const QVariantMap ss = studio.streamSettings();
		check(ss["server"].toString() == "rtmp://127.0.0.1:1935/live" && ss["delay"].toInt() == 3 && ss["hasKey"].toBool(), "stream settings restored and the key is back from the vault");
		check(!QVariant(ss).toString().contains("PERSIST-SENTINEL"), "the key is still never read back into the UI");
		check(qAbs(studio.audio()["desktop"].toMap()["volumeDb"].toDouble() + 12.5) < 0.01 && studio.audio()["desktop"].toMap()["muted"].toBool(), "fader and mute restored");
		check(studio.audio()["mic"].toMap()["state"].toString() == "off", "the microphone is still off: nothing starts listening unasked");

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
		check(studio.profiles().size() == 2 && !studio.streamSettings()["hasKey"].toBool() && studio.recordingSettings()["container"].toString() == "mkv" &&
			      studio.videoSettings()["width"].toInt() == 1920, "a new profile starts from defaults (1920x1080), without the key");
		studio.librarySwitch("profile", defPro);
		check(studio.streamSettings()["hasKey"].toBool() && studio.recordingSettings()["container"].toString() == "mp4", "switching back brings the settings and the key");
		check(studio.videoSettings()["width"].toInt() == 1080, "the canvas belongs to the profile");
		const QString exportProfile = studio.dataFolder() + "/exported-profile.json";
		studio.libraryExport("profile", defPro, exportProfile);
		QFile pf(exportProfile);
		check(pf.open(QIODevice::ReadOnly) && !pf.readAll().contains("PERSIST-SENTINEL"), "an exported profile never contains the key");
		studio.libraryImport("profile", exportProfile);
		const QString imported = byName(studio.profiles(), "Default (2)");
		studio.librarySwitch("profile", imported);
		check(!imported.isEmpty() && !studio.streamSettings()["hasKey"].toBool() && studio.streamSettings()["delay"].toInt() == 3, "an imported profile has the settings but not the key");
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
		check(studio.notice().contains("could not be saved"), "a failed save is reported");
		QFile::remove(col);
		check(QDir().rename(moved, col), "restore the folder");
		studio.saveNow();
		studio.dismissNotice();
		studio.saveNow();
		check(studio.notice().isEmpty(), "saving works again and nothing new is reported");
		const QString unsaved = studio.scenes().last().toMap()["id"].toString();
		studio.selectScene(studio.scenes().first().toMap()["id"].toString()); // the on-air scene cannot be deleted
		studio.deleteScene(unsaved);
		check(studio.scenes().size() == 2, "test scene removed");
	}
	if (phase == "hold") { // keeps the data folder open until the file "release" appears (scripts/verify-persist.py)
		waitFor([] { return false; }, 2600); // let this window finish its own startup autosave before anyone watches the files
		std::printf("READY\n");
		std::fflush(stdout);
		waitFor([&] { return QFileInfo::exists(studio.dataFolder() + "/release"); }, 60000);
	}
	if (phase == "second") { // a second window on a folder that is in use
		check(studio.notice().contains("already open"), "the second window says the setup is in use");
		check(studio.collections().isEmpty() && studio.scenes().size() == 1, "it starts empty");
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
	if (phase == "clean") {
		check(studio.notice().isEmpty(), "after a normal exit there is no crash notice");
		check(studio.scenes().size() == 2 && studio.streamSettings()["hasKey"].toBool() && studio.recordingSettings()["container"].toString() == "mp4" && studio.videoSettings()["width"].toInt() == 1920 && studio.videoSettings()["fps"].toString() == "60", "everything is still there (canvas as the video phase left it)");
	}
	std::printf(failed ? "persist %s: %d FAILED\n" : "persist %s: all passed\n", qPrintable(phase), failed);
	return failed ? 1 : 0;
}

} // namespace

int main(int argc, char *argv[])
{
	QGuiApplication app(argc, argv);
	QGuiApplication::setApplicationName("GetUp");
	QQuickStyle::setStyle("Basic"); // customized with Theme tokens; native styles would fight the design system

	const bool smoke = app.arguments().contains("--smoke");
	const bool selftest = app.arguments().contains("--selftest");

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
	QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
	if (!smoke) // the smoke test has no GPU/engine by design (offscreen, software scene graph)
		engine.rootContext()->setContextProperty("studioController", &studio);
	engine.loadFromModule("GetUp", "Main");
	if (engine.rootObjects().isEmpty())
		return 1; // local QML loads synchronously, so empty means the scene failed
	auto *win = qobject_cast<QQuickWindow *>(engine.rootObjects().first());

	if (!smoke) {
		win->setProperty("studio", QVariant::fromValue(&studio));
		studio.start(); // before attaching, so a preview created on attach finds a running engine
		if (auto *host = win->findChild<PreviewHost *>("previewHost"))
			studio.attachPreview(host);
		if (app.arguments().contains("--demo-source")) { // visual checks: put something on air and take focus
			studio.addSource("color", "Gray");
			win->raise();
			win->requestActivate();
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
			rc = selfTest(studio, win);
			QCoreApplication::exit(rc);
		});
		app.exec();
		return rc;
	}
	return app.exec();
}
