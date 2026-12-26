#include "StudioController.h"
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>
#include <shlobj_core.h>

#include "Platforms.h"
#include "PreviewHost.h"
#include "SourceCatalog.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QGuiApplication>
#include <QJsonObject>
#include <QLocale>
#include <QSettings>
#include <QFileInfo>
#include <QUrl>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QScreen>
#include <QStandardPaths>
#include <QUuid>
#include <algorithm>
#include <set>
#include <tuple>
#include <cmath>

using namespace getup::obs;


// Size shown to the user is what is drawn: (source size - crop) * scale. Without a first frame the source
// size is 0, so the size is unknown and cannot be edited (position, rotation and crop still can).
QVariantMap selectionMap(const ItemInfo &i, const SourceInfo &s)
{
	const ItemTransform &t = i.transform;
	const bool known = s.width > 0 && s.height > 0;
	return {{"id", QString::fromStdString(i.id)},
		{"name", QString::fromStdString(i.sourceName)},
		{"typeId", QString::fromStdString(s.typeId)},
		{"locked", i.locked},
		{"sizeKnown", known},
		{"sourceWidth", int(s.width)},
		{"sourceHeight", int(s.height)},
		{"x", double(t.posX)},
		{"y", double(t.posY)},
		{"width", known ? double(std::abs(t.scaleX)) * (int(s.width) - t.cropLeft - t.cropRight) : 0.0},
		{"height", known ? double(std::abs(t.scaleY)) * (int(s.height) - t.cropTop - t.cropBottom) : 0.0},
		{"rotation", double(t.rotation)},
		{"flipX", t.scaleX < 0},
		{"flipY", t.scaleY < 0},
		{"cropLeft", t.cropLeft},
		{"cropTop", t.cropTop},
		{"cropRight", t.cropRight},
		{"cropBottom", t.cropBottom}};
}


namespace {
const char *typeName(PropType t)
{
	switch (t) {
	case PropType::Bool: return "bool";
	case PropType::Int: return "int";
	case PropType::Float: return "float";
	case PropType::Text: return "text";
	case PropType::Path: return "path";
	case PropType::List: return "list";
	case PropType::Color: return "color";
	case PropType::Button: return "button";
	case PropType::Font: return "font";
	case PropType::EditableList: return "editable_list";
	case PropType::FrameRate: return "frame_rate";
	case PropType::Group: return "group";
	case PropType::Info: return "info";
	default: return "unsupported";
	}
}
} // namespace

StudioController::~StudioController() { shutdown(); }

QVariantMap StudioController::idleStream()
{
	return {{"state", "idle"}, {"seconds", 0.0}, {"bytes", 0}, {"kbps", 0.0}, {"frames", 0}, {"dropped", 0}, {"congestion", 0.0}, {"reconnects", 0},
		{"attempt", 0}, {"cancelling", false}, {"error", ""}, {"host", ""}, {"outcome", ""}, {"text", ""}};
}

StudioController::StudioController(QObject *parent) : QObject(parent), dataDir_(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation))
{
	saveTimer_.setSingleShot(true);
	saveTimer_.setInterval(1500); // debounce: a drag or a typed value is one save
	connect(&saveTimer_, &QTimer::timeout, this, &StudioController::saveNow);
	cutTimer_.setTimerType(Qt::PreciseTimer);
	cutTimer_.setInterval(10);
	connect(&cutTimer_, &QTimer::timeout, this, [this] {
		if (!studio_ || studio_->preparedReady() || cutDeadline_.hasExpired())
			finishCut();
	});
	settleTimer_.setInterval(250);
	connect(&settleTimer_, &QTimer::timeout, this, [this] {
		if (!studio_ || !studio_->settle())
			refresh(); // also stops it
	});
	audioTimer_.setInterval(33);
	connect(&audioTimer_, &QTimer::timeout, this, &StudioController::pollAudio);
	vcamTimer_.setInterval(500);
	connect(&vcamTimer_, &QTimer::timeout, this, &StudioController::pollVirtualCam);
	remuxTimer_.setInterval(250);
	connect(&remuxTimer_, &QTimer::timeout, this, &StudioController::pollConversions);
	replayTimer_.setInterval(500);
	connect(&replayTimer_, &QTimer::timeout, this, &StudioController::pollReplay);
	recTimer_.setInterval(500);
	connect(&recTimer_, &QTimer::timeout, this, &StudioController::pollRecording);
	streamTimer_.setInterval(500);
	connect(&streamTimer_, &QTimer::timeout, this, &StudioController::pollStream);
	streaming_ = idleStream();
	recording_ = {{"state", "idle"}, {"seconds", 0.0}, {"bytes", 0}, {"frames", 0}, {"dropped", 0}, {"path", ""}, {"paths", QStringList{}}, {"error", ""}};
}

bool StudioController::start()
{
	RuntimeConfig cfg;
	// <stage>/bin/64bit/GetUp.exe -> <stage>
	cfg.stageRoot = QDir(QCoreApplication::applicationDirPath()).absoluteFilePath("../..").toStdWString();
	cfg.stageRoot = std::filesystem::weakly_canonical(cfg.stageRoot);
	cfg.cacheDir = QDir(dataDir_).filePath("cache").toStdWString(); // never next to the program: it can be read-only there
	// Before the engine, so an engine failure is still shown in the chosen theme. Unknown or mistyped values keep the default.
	const QJsonObject look = getup::storage::loadJson(appDocPath()).doc.value("appearance").toObject();
	for (auto it = look.begin(); it != look.end(); ++it)
		applyAppearance(it.key(), it.value().toVariant());
	readSystemAppearance();
	emit appearanceChanged(); // the interface is already there, and the line above only tells what is different in Windows
	QObject::connect(qGuiApp, &QGuiApplication::applicationStateChanged, this, [this] {
		readSystemAppearance();
		if (hotkeysBlocked_ && qGuiApp->applicationState() == Qt::ApplicationActive)
			applyHotkeys(); // the program that held the keys may be closed by now
	});
	const std::vector<GpuAdapter> adapters = listGpuAdapters();
	const int savedGpu = getup::storage::loadJson(appDocPath()).doc.value("gpuAdapter").toInt(0);
	auto known = [&](int i) { return std::any_of(adapters.begin(), adapters.end(), [&](const GpuAdapter &a) { return int(a.index) == i; }); };
	cfg.adapter = known(savedGpu) ? uint32_t(savedGpu) : 0;
	auto rt = ObsRuntime::create(cfg);
	if (!rt && cfg.adapter != 0) { // a GPU that was removed or disabled must not stop GetUp from opening
		startupNote_ = "The saved graphics adapter could not be used, so GetUp started on the first one. Choose another in Settings > Video.";
		cfg.adapter = 0;
		rt = ObsRuntime::create(cfg);
	}
	if (!rt) {
		engineError_ = QString::fromStdString(rt.error.message);
		failedLog_ = rt.error.logTail;
		if (rt.error.code == "graphics_unsupported")
			engineError_ += " Use a Direct3D 11 capable GPU, or switch the app to the other GPU in Windows graphics settings.";
		emit stateChanged();
		return false;
	}
	runtime_ = std::move(*rt.value);
	QVariantList gpuChoices;
	QString activeName;
	for (const GpuAdapter &a : adapters) {
		gpuChoices.append(QVariantMap{{"label", QString("%1 (%2 MB)").arg(QString::fromStdString(a.name)).arg(a.vramMb)}, {"value", int(a.index)}});
		if (a.index == cfg.adapter)
			activeName = QString::fromStdString(a.name);
	}
	gpu_ = {{"active", int(cfg.adapter)}, {"saved", int(cfg.adapter)}, {"activeName", activeName}, {"choices", gpuChoices}, {"restartNeeded", false}};
	emit gpuChanged();
	studio_ = std::make_unique<Studio>(*runtime_);
	for (auto &r : recorder_)
		r = std::make_unique<Recorder>(*runtime_);
	remux_ = std::make_unique<RemuxQueue>();
	replayBuffer_ = std::make_unique<ReplayBuffer>(*runtime_);
	virtualCam_ = std::make_unique<VirtualCam>(*runtime_);
	vcam_["installed"] = VirtualCam::installed();
	for (const std::string &n : listStreamServices())
		streamServices_.append(QString::fromStdString(n));
	// OBS layout: desktop audio on output channel 1, mic/aux on 3. Desktop captures the default output from the
	// start (like OBS); the microphone stays off until the user picks a device, so nothing listens unasked.
	mixer_ = std::make_unique<AudioMixer>(*runtime_);
	Status audioStatus = mixer_->addStrip({"desktop", "Desktop Audio", "wasapi_output_capture", 1});
	if (audioStatus.ok())
		audioStatus = mixer_->addStrip({"mic", "Mic/Aux", "wasapi_input_capture", 3});
	if (audioStatus.ok()) // one application at a time; shortcut: more strips when someone needs two
		audioStatus = mixer_->addStrip({"app", "App Audio", "wasapi_process_output_capture", 4, "window"});
	if (audioStatus.ok())
		audioStatus = mixer_->setDevice("desktop", "default");
	{
		const QJsonObject app = getup::storage::loadJson(appDocPath()).doc;
		monitorId_ = app.value("monitorDevice").toString("default");
		monitorName_ = app.value("monitorDeviceName").toString();
		if (monitorId_ != "default") // a device that is gone simply stays silent until it returns
			mixer_->setMonitorDevice(monitorId_.toStdString(), monitorName_.toStdString());
	}
	audioError_ = QString::fromStdString(audioStatus.error.message);
	for (const StripInfo &i : mixer_->strips())
		audioKeys_.append(QString::fromStdString(i.key));
	emit audioKeysChanged();
	publishAudio();
	emit audioChanged(); // also carries audioError
	for (const EncoderOption &e : listEncoders(true))
		videoEncoders_.append(QVariantMap{{"id", QString::fromStdString(e.id)}, {"label", QString::fromStdString(e.label)}, {"codec", obs_get_encoder_codec(e.id.c_str())}});
	for (const EncoderOption &e : listEncoders(false))
		audioEncoders_.append(QVariantMap{{"id", QString::fromStdString(e.id)}, {"label", QString::fromStdString(e.label)}});
	hotkeys_ = std::make_unique<GlobalHotkeys>();
	connect(hotkeys_.get(), &GlobalHotkeys::pressed, this, &StudioController::runHotkey, Qt::QueuedConnection); // never inside whatever ran the message loop
	connect(hotkeys_.get(), &GlobalHotkeys::captured, this, &StudioController::hotkeyCaptured);
	initPersistence(); // profile (recording/stream settings, saved key) and scene collection; a fresh install gets "Scene 1"
	refresh();
	if (hotkeysBlocked_)
		setNotice((notice_.isEmpty() ? QStringList{} : QStringList{notice_}) << "Some global hotkeys are not active because another program uses their keys. See Settings, Hotkeys.");
	emit streamChanged();
	emit streamSettingsChanged();
	emit recordingChanged(); // settings and encoder lists now exist; QML may have bound to them while empty
	return true;
}

void StudioController::attachPreview(PreviewHost *host, bool vertical) { attachDisplay(host, edit_[vertical], true, vertical); }
void StudioController::attachProgram(PreviewHost *host, bool vertical) { attachDisplay(host, air_[vertical], false, vertical); }

// One native display per host. The edit displays also take pointer input and show the preview scene in Studio Mode;
// the program displays always show what is on air.
void StudioController::attachDisplay(PreviewHost *host, Screen &screen, bool edit, bool vertical)
{
	std::unique_ptr<Preview> &slot = screen.display;
	screen.host = host;
	auto create = [this, host, &slot](quintptr hwnd, int w, int h) {
		if (!runtime_ || slot)
			return;
		auto p = Preview::create(*runtime_, reinterpret_cast<void *>(hwnd), uint32_t(w), uint32_t(h));
		if (p) {
			slot = std::move(*p.value);
			slot->setUiScale(float(host->pixelRatio()));
			slot->setBars(host->bars().rgb() & 0xFFFFFF);
			syncDisplays();
			updateOverlay();
			message_.clear();
		} else {
			// A failed preview never stops the studio or an output (PLAN 3.3).
			message_ = QString::fromStdString("Preview unavailable: " + p.error.message);
		}
		emit stateChanged();
	};
	connect(host, &PreviewHost::surfaceReady, this, create);
	if (edit) {
		connect(host, &PreviewHost::pointerPressed, this, [this, vertical](qreal x, qreal y, int m) {
			if (vertical != editVertical_) { // a press on the other picture edits that one
				editVertical(vertical);
				selected_.clear(); // its handles were not there to be seen
			}
			previewPress(x, y, m);
		});
		connect(host, &PreviewHost::pointerMoved, this, [this, host, vertical](qreal x, qreal y, int m, bool down) {
			if (vertical == editVertical_)
				previewMove(x, y, m, down);
			else
				host->setPointerCursor(Qt::ArrowCursor);
		});
		connect(host, &PreviewHost::pointerReleased, this, [this](qreal x, qreal y, int m) { previewRelease(x, y, m); });
	}
	connect(host, &PreviewHost::surfaceResized, this, [&slot](int w, int h) {
		if (slot)
			slot->resize(uint32_t(w), uint32_t(h));
	});
	connect(host, &PreviewHost::barsChanged, this, [&slot, host] {
		if (slot)
			slot->setBars(host->bars().rgb() & 0xFFFFFF);
	});
	connect(host, &PreviewHost::surfaceVisibleChanged, this, [&slot](bool visible) {
		if (slot)
			slot->setEnabled(visible);
	});
	connect(host, &PreviewHost::surfaceAboutToBeDestroyed, this, [this, &slot] {
		slot.reset();
		emit stateChanged();
	});
	// The window may have been shown before this subscriber (and the engine) existed: catch up.
	if (host->surfaceIsReady()) {
		create(host->nativeHandle(), host->physicalSize().width(), host->physicalSize().height());
		if (slot)
			slot->setEnabled(host->surfaceVisible());
	}
}

Id StudioController::editScene() const
{
	if (!studio_)
		return {};
	if (studioMode_ && !studio_->previewScene().empty())
		return studio_->previewScene();
	return studio_->preparedScene().empty() ? studio_->programScene() : studio_->preparedScene();
}

void StudioController::syncDisplays()
{
	if (!studio_)
		return;
	const bool showPreviewScene = studioMode_ && !studio_->previewScene().empty();
	for (const bool v : {false, true}) {
		obs_canvas_t *canvas = v ? studio_->verticalCanvas() : nullptr;
		if (edit_[v].display)
			edit_[v].display->setScene(showPreviewScene ? studio_->sceneSource(v ? getup::obs::verticalOf(editScene()) : editScene()) : nullptr, canvas);
		if (air_[v].display)
			air_[v].display->setScene(nullptr, canvas);
	}
}

void StudioController::releaseVertical()
{
	for (Screen *s : {&edit_[1], &air_[1]})
		if (s->display)
			s->display->setScene(nullptr);
}

void StudioController::setVertical(bool on)
{
	if (!studio_)
		return;
	editVertical(false);
	releaseVertical();
	const Status s = studio_->setVertical(on);
	editVertical(on && s.ok());
	if (!s.ok())
		report(s);
}

void StudioController::editVertical(bool on)
{
	drag_ = {};
	editVertical_ = on && studio_ && studio_->vertical();
	if (!selected_.empty())
		selected_ = editVertical_ ? getup::obs::verticalOf(getup::obs::horizontalOf(selected_)) : getup::obs::horizontalOf(selected_);
	refresh();
}

void StudioController::arrangeVertical(const QString &layout)
{
	static const QMap<QString, getup::obs::Layout> layouts{{"cameraAbove", getup::obs::Layout::CameraAbove}, {"fullGame", getup::obs::Layout::FullGame}, {"wholeGame", getup::obs::Layout::WholeGame}};
	if (studio_ && layouts.contains(layout))
		report(studio_->arrangeVertical(editScene(), layouts[layout]));
}

// An undo or a redo is shown in the format it is about.
void StudioController::showFormat(getup::obs::Format f)
{
	if (f != getup::obs::Format::Both && studio_->vertical() && (f == getup::obs::Format::Vertical) != editVertical_)
		editVertical(!editVertical_);
}

void StudioController::setStudioMode(bool on)
{
	if (!studio_ || on == studioMode_)
		return;
	finishCut();
	studioMode_ = on;
	selected_.clear();
	// Entering: Preview starts on the scene that is on air (like OBS), so nothing jumps. Leaving: Preview is dropped.
	report(studio_->setPreviewScene(on ? studio_->programScene() : Id{}));
}

void StudioController::setTransition(const QString &typeId, int durationMs)
{
	if (studio_)
		report(studio_->setTransition(typeId.toStdString(), durationMs));
}

QVariantList StudioController::transitionProperties() { return studio_ ? propertyList(studio_->sourcePtr(getup::obs::kTransitionSourceId)) : QVariantList{}; }

void StudioController::setTransitionProperty(const QString &name, const QString &value)
{
	if (studio_)
		report(getup::obs::setProperty(*studio_, getup::obs::kTransitionSourceId, name.toStdString(), value.toStdString()));
	markDirty();
}

void StudioController::transitionToProgram()
{
	if (!studio_ || !studioMode_)
		return;
	finishCut(); // pressed again while the last one waits: two transitions
	selected_.clear(); // the edited scene changes with the swap
	const Id next = studio_->previewScene();
	if (next.empty() || next == studio_->programScene())
		return report(studio_->transitionToProgram()); // refused, with the reason
	cutTo(next);
}

void StudioController::cutTo(const Id &scene)
{
	if (cutTimer_.isActive() && scene == studio_->preparedScene())
		return; // already waiting for it
	if (Status st = studio_->prepareScene(scene); !st.ok())
		return report(st);
	if (studio_->preparedReady())
		return finishCut();
	cutDeadline_.setRemainingTime(kCutWaitMs);
	cutTimer_.start();
	report({}); // the lists already show the new scene
}

void StudioController::finishCut()
{
	cutTimer_.stop();
	const Id next = studio_ ? studio_->preparedScene() : Id{};
	if (!next.empty())
		report(next == studio_->previewScene() ? studio_->transitionToProgram() : studio_->setProgramScene(next));
}

void StudioController::report(const Status &s)
{
	message_ = s.ok() ? QString() : QString::fromStdString(s.error.message);
	refresh();
}

void StudioController::openProjector(const QString &sceneId, bool fullscreen)
{
	if (!runtime_ || !studio_)
		return;
	for (auto &p : projectors_)
		if (p->sceneId() == sceneId) {
			if (fullscreen && p->visibility() != QWindow::FullScreen)
				p->showFullScreen();
			p->raise();
			p->requestActivate();
			return;
		}
	QString title = "GetUp - Program";
	obs_source_t *scene = nullptr;
	if (!sceneId.isEmpty()) {
		scene = studio_->sceneSource(sceneId.toStdString());
		if (!scene)
			return report(Status{Error{"not_found", "That scene no longer exists.", {}}});
		for (const SceneInfo &s : studio_->scenes())
			if (s.id == sceneId.toStdString())
				title = "GetUp - " + QString::fromStdString(s.name);
	}
	QScreen *screen = edit_[0].host && edit_[0].host->window() ? edit_[0].host->window()->screen() : nullptr;
	auto p = std::make_unique<Projector>(*runtime_, sceneId, title, fullscreen, screen);
	if (!p->ready())
		return report(Status{Error{"preview_failed", p->error().isEmpty() ? "The projector window could not start its display." : p->error().toStdString(), {}}});
	p->display()->setScene(scene);
	// The close event runs inside the window: remove it after the event returns.
	connect(p.get(), &Projector::closed, this, [this](Projector *self) {
		QMetaObject::invokeMethod(this, [this, self] {
			std::erase_if(projectors_, [self](const auto &q) { return q.get() == self; });
			emit projectorsChanged();
		}, Qt::QueuedConnection);
	});
	projectors_.push_back(std::move(p));
	emit projectorsChanged();
	report({});
}

void StudioController::closeProjectors()
{
	if (projectors_.empty())
		return;
	projectors_.clear();
	emit projectorsChanged();
}

quint64 StudioController::projectorDraws(const QString &sceneId) const
{
	for (const auto &p : projectors_)
		if (p->sceneId() == sceneId && p->display())
			return p->display()->drawCount();
	return 0;
}

void StudioController::refresh()
{
	if (studio_ && !projectors_.empty() && std::erase_if(projectors_, [&](const auto &p) { return !p->sceneId().isEmpty() && !studio_->sceneSource(p->sceneId().toStdString()); }))
		emit projectorsChanged(); // a deleted scene takes its projector with it
	if (studio_ && studioMode_ && studio_->previewScene().empty() && !studio_->programScene().empty())
		studio_->setPreviewScene(studio_->programScene()); // e.g. after loading another collection
	if (editVertical_ && !studio_->vertical()) // e.g. another collection
		editVertical_ = false;
	if (studio_ && !destinations_.empty() && plannedVertical_ != studio_->vertical()) { // without it nobody can get the vertical picture
		plannedVertical_ = studio_->vertical();
		publishStreamSettings();
		emit streamChanged();
		emit streamSettingsChanged();
	}
	if (studio_ && studio_->settle())
		settleTimer_.start();
	else
		settleTimer_.stop();
	markDirty(); // every studio edit ends here; selection-only refreshes cost one identical autosave
	scenes_.clear();
	items_.clear();
	kinds_.clear();
	selection_.clear();
	if (studio_) {
		const Id program = studio_->programScene(), edit = editScene();
		const std::vector<SourceInfo> sources = studio_->sources();
		for (const SceneInfo &s : studio_->scenes()) {
			scenes_.append(QVariantMap{{"id", QString::fromStdString(s.id)}, {"name", QString::fromStdString(s.name)}, {"program", s.id == program},
						   {"preview", studioMode_ && s.id == studio_->previewScene()}, {"editing", s.id == edit}});
		}
		for (const ItemInfo &i : studio_->scene(shownScene()).items) {
			items_.append(QVariantMap{{"id", QString::fromStdString(i.id)},
						  {"name", QString::fromStdString(i.sourceName)},
						  {"visible", i.visible},
						  {"locked", i.locked}});
			if (i.id == selected_)
				for (const SourceInfo &src : sources)
					if (src.id == i.sourceId)
						selection_ = selectionMap(i, src);
		}
		if (selection_.isEmpty())
			selected_.clear(); // the item was removed or the on-air scene changed
		for (const SourceKind &k : getup::obs::sourceKinds())
			kinds_.append(QVariantMap{{"key", QString::fromStdString(k.key)},
						  {"label", QString::fromStdString(k.label)},
						  {"available", k.available},
						  {"reason", QString::fromStdString(k.reason)}});
	}
	transition_ = studio_ ? QVariantMap{{"type", QString::fromStdString(studio_->transitionType())}, {"durationMs", studio_->transitionDurationMs()},
					    {"cut", studio_->transitionType() == getup::obs::kCutTransition}}
			      : QVariantMap{};
	transitionTypes_.clear();
	if (studio_ && runtime_)
		for (const getup::obs::TransitionType &t : getup::obs::transitionTypes())
			transitionTypes_.append(QVariantMap{{"id", QString::fromStdString(t.id)}, {"name", QString::fromStdString(t.name)}});
	syncDisplays();
	updateOverlay();
	refreshHotkeys();
	emit stateChanged();
	emit selectionChanged();
}

void StudioController::addScene(const QString &name)
{
	if (!studio_)
		return;
	auto r = studio_->createScene(name.toStdString());
	if (!r)
		return report(Status{r.error});
	selectScene(QString::fromStdString(*r.value)); // on air, or into Preview in Studio Mode
}

void StudioController::selectScene(const QString &id)
{
	if (!studio_)
		return;
	if (studioMode_) {
		finishCut();
		selected_.clear();
		return report(studio_->setPreviewScene(id.toStdString())); // Studio Mode: only Transition puts it on air
	}
	cutTo(id.toStdString());
}

void StudioController::duplicateScene(const QString &id)
{
	if (!studio_)
		return;
	for (const SceneInfo &s : studio_->scenes())
		if (s.id == id.toStdString()) {
			auto r = studio_->duplicateScene(s.id, s.name + " copy");
			return r ? selectScene(QString::fromStdString(*r.value)) : report(Status{r.error});
		}
}

// The on-air scene cannot be deleted: outside Studio Mode the program first moves to another scene (cut, like the old
// button did); in Studio Mode the program stays and only a scene that is not on air can go.
void StudioController::deleteScene(const QString &id)
{
	if (!studio_)
		return;
	finishCut();
	const std::vector<SceneInfo> all = studio_->scenes();
	if (all.size() < 2) // the program channel always needs a scene
		return report(Status{Error{"last_scene", "The last scene cannot be deleted.", {}}});
	if (id.toStdString() == studio_->programScene()) {
		if (studioMode_)
			return report(Status{Error{"scene_active", "The scene on air cannot be deleted: send another scene to Program first.", {}}});
		for (const SceneInfo &s : all)
			if (s.id != studio_->programScene()) {
				// shortcut: this cut does not wait, so its captures open black for some frames; use cutTo if deleting while on air matters
				if (Status st = studio_->setProgramScene(s.id); !st.ok())
					return report(st);
				break;
			}
	}
	QString name;
	for (const SceneInfo &s : all)
		if (s.id == id.toStdString())
			name = QString::fromStdString(s.name);
	const Status s = studio_->deleteScene(id.toStdString());
	report(s);
	if (s.ok()) {
		message_ = QString("%1 was deleted. Undo brings it back.").arg(name);
		emit stateChanged();
	}
}

void StudioController::renameScene(const QString &id, const QString &name)
{
	if (studio_)
		report(studio_->renameScene(id.toStdString(), name.trimmed().toStdString()));
}

void StudioController::moveScene(const QString &id, int dir)
{
	if (studio_)
		report(studio_->moveScene(id.toStdString(), dir < 0 ? Move::Up : Move::Down));
}

void StudioController::arrange(const QString &itemId, const QString &how)
{
	static const std::pair<const char *, Arrange> kinds[] = {{"flipH", Arrange::FlipH}, {"flipV", Arrange::FlipV}, {"fit", Arrange::Fit},
								 {"stretch", Arrange::Stretch}, {"center", Arrange::Center},
								 {"centerH", Arrange::CenterH}, {"centerV", Arrange::CenterV}};
	if (!studio_)
		return;
	for (const auto &[name, kind] : kinds)
		if (how == name)
			return report(studio_->arrangeItem(itemId.toStdString(), kind));
	report(Status{Error{"config_invalid", "Unknown arrange action.", {}}});
}

void StudioController::addSource(const QString &kindKey, const QString &name)
{
	if (!studio_)
		return;
	const auto kinds = getup::obs::sourceKinds();
	const SourceKind *k = findKind(kinds, kindKey.toStdString());
	if (!k || !k->available)
		return report(Status{Error{"source_unsupported", k ? k->reason : "Unknown source kind.", {}}});
	if (k->key == "display" || k->key == "window" || k->key == "video_device" || k->key == "game")
		return report(Status{Error{"target_required", "Choose a target for this capture first.", {}}});
	std::string settings;
	if (k->key == "image" || k->key == "media")
		return report(Status{Error{"target_required", "Choose a file for this source first.", {}}});
	if (k->key == "text") // a readable default; the Inspector edits text, font and colour
		settings = R"({"text":"Text","font":{"face":"Arial","size":96,"style":"Regular","flags":0},"color":4294967295,"extents":false})";
	if (k->key == "color")
		settings = "{\"color\":4283782485,\"width\":" + std::to_string(runtime_->config().width) + ",\"height\":" + std::to_string(runtime_->config().height) + "}"; // 0xFF555555 ABGR; fills the canvas
	auto src = studio_->createSource(k->upstreamId, name.toStdString(), settings);
	if (!src)
		return report(Status{src.error});
	for (const SceneInfo &s : studio_->scenes())
		if (s.id == editScene()) {
			auto item = studio_->addItem(s.id, *src.value);
			return item ? report({}) : report(Status{item.error});
		}
}

// Image and media sources take a local file; the name defaults to the file name.
void StudioController::addFileSource(const QString &kindKey, const QString &fileUrl)
{
	if (!studio_)
		return;
	const QString path = fileUrl.startsWith("file:") ? QUrl(fileUrl).toLocalFile() : fileUrl;
	const auto kinds = getup::obs::sourceKinds();
	const SourceKind *k = findKind(kinds, kindKey.toStdString());
	if ((kindKey != "image" && kindKey != "media") || !k || !k->available)
		return report(Status{Error{"source_unsupported", "This source class is not available.", {}}});
	if (!QFileInfo(path).isFile())
		return report(Status{Error{"invalid_path", "That file does not exist.", {}}});
	DataRef d(obs_data_create());
	if (kindKey == "image") {
		obs_data_set_string(d.get(), "file", path.toUtf8().constData());
	} else {
		obs_data_set_bool(d.get(), "is_local_file", true);
		obs_data_set_string(d.get(), "local_file", path.toUtf8().constData());
		obs_data_set_bool(d.get(), "looping", false);
	}
	auto src = studio_->createSource(k->upstreamId, QFileInfo(path).completeBaseName().toStdString(), obs_data_get_json(d.get()));
	if (!src)
		return report(Status{src.error});
	auto item = studio_->addItem(editScene(), *src.value);
	if (!item) {
		studio_->deleteSource(*src.value);
		return report(Status{item.error});
	}
	report({});
}

void StudioController::removeItem(const QString &id) { if (studio_) report(studio_->removeItem(id.toStdString())); }
void StudioController::setVisible(const QString &id, bool v) { if (studio_) report(studio_->setVisible(id.toStdString(), v)); }
void StudioController::setLocked(const QString &id, bool v) { if (studio_) report(studio_->setLocked(id.toStdString(), v)); }
void StudioController::moveItem(const QString &id, int dir) { if (studio_) report(studio_->moveItem(id.toStdString(), dir > 0 ? Move::Up : Move::Down)); }
void StudioController::pollRecording()
{
	if (!recorder_[0])
		return;
	static const char *names[] = {"idle", "starting", "recording", "stopping", "paused"};
	static const int rank[] = {0, 4, 3, 2, 1};
	const bool two = recUsed_[0] && recUsed_[1];
	RecorderInfo i; // of both files together
	i.canPause = true;
	QStringList paths, errors, say;
	for (int v : {0, 1}) {
		if (!recUsed_[v])
			continue;
		const RecorderInfo one = recorder_[v]->info();
		const bool active = one.state != RecorderState::Idle, ended = std::exchange(recActive_[v], active) && !active;
		if (rank[int(one.state)] > rank[int(i.state)])
			i.state = one.state;
		i.seconds = std::max(i.seconds, one.seconds);
		i.bytes += one.bytes;
		i.frames += one.frames;
		i.droppedFrames += one.droppedFrames;
		i.freeBytes = std::max(i.freeBytes, one.freeBytes);
		i.lowSpace |= one.lowSpace;
		i.stalled |= one.stalled;
		i.canPause &= one.canPause || !active;
		if (!one.path.empty())
			paths << QDir::toNativeSeparators(QString::fromStdWString(one.path.wstring()));
		if (!one.lastError.empty())
			errors << (two ? v ? "Vertical: " : "Horizontal: " : "") + QString::fromStdString(one.lastError);
		if (ended && !one.lastError.empty()) // it died on its own: say so in the status line, also when the other one goes on
			say << errors.last();
	}
	i.canPause &= i.state != RecorderState::Idle;
	const bool wasLow = recording_.value("lowSpace").toBool();
	recording_ = {{"state", names[int(i.state)]},
		      {"seconds", i.seconds},
		      {"bytes", qulonglong(i.bytes)},
		      {"frames", i.frames},
		      {"dropped", i.droppedFrames},
		      {"freeBytes", qulonglong(i.freeBytes)},
		      {"lowSpace", i.lowSpace},
		      {"stalled", i.stalled},
		      {"canPause", i.canPause},
		      {"path", paths.value(0)},
		      {"paths", paths},
		      {"error", errors.join(" ")}};
	if (i.state == RecorderState::Idle)
		recTimer_.stop();
	if (!say.isEmpty()) {
		message_ = say.join(" ");
		emit stateChanged();
	}
	if (i.lowSpace && !wasLow) {
		message_ = QStringLiteral("Low disk space: %1 GB free in the recording folder.").arg(i.freeBytes / 1073741824.0, 0, 'f', 1);
		emit stateChanged();
	}
	emit recordingChanged();
}

void StudioController::pollVirtualCam()
{
	if (!virtualCam_)
		return;
	const VirtualCamInfo i = virtualCam_->info();
	static const char *names[] = {"idle", "running", "stopping"};
	vcam_ = {{"state", names[int(i.state)]}, {"installed", VirtualCam::installed()}, {"error", QString::fromStdString(i.lastError)}};
	if (i.state == VirtualCamState::Idle)
		vcamTimer_.stop();
	emit virtualCamChanged();
}

QUrl StudioController::notices() const { return QUrl::fromLocalFile(QDir::cleanPath(QCoreApplication::applicationDirPath() + "/../../licenses/THIRD-PARTY-NOTICES.txt")); }
QString StudioController::appDocPath() const { return QDir(dataDir_).filePath("config/app.json"); }

bool StudioController::saveAppDoc()
{
	QVariantMap look = appearance_;
	look.removeIf([](const auto &i) { return i.key().startsWith("system"); }); // read from Windows every time
	QString why;
	appDirty_ = !getup::storage::saveJson(appDocPath(), {{"activeCollection", activeCollection_}, {"activeProfile", activeProfile_}, {"gpuAdapter", gpu_["saved"].toInt()}, {"setupPending", setupPending_},
		{"monitorDevice", monitorId_}, {"monitorDeviceName", monitorName_},
		{"appearance", QJsonObject::fromVariantMap(look)},
		{"hotkeys", hotkeysDoc()}, {"layout", QJsonObject::fromVariantMap(layout_)}}, &why);
	if (appDirty_)
		setSaving("failed", why);
	return !appDirty_;
}

bool StudioController::applyAppearance(const QString &key, const QVariant &value)
{
	static const QMap<QString, QStringList> choices{{"theme", {"system", "dark", "light"}}, {"density", {"compact", "normal", "roomy"}}, {"style", {"solid", "glass"}}, {"glass", {"clear", "normal", "tinted"}},
							{"textScale", {"0", "100", "110", "125", "150"}}}; // percent; 0 = the text size of Windows
	const bool flag = key == "tiktokZones" || key == "bothFormats" || key == "highContrast" || key == "reducedMotion" || key == "reducedTransparency" || key == "performance" || key == "preview";
	if (choices.contains(key) ? value.typeId() != QMetaType::QString || !choices[key].contains(value.toString()) : !flag || value.typeId() != QMetaType::Bool)
		return false;
	appearance_[key] = value;
	audioTimer_.setInterval(appearance_["performance"].toBool() ? 100 : 33);
	return true;
}

void StudioController::setAppearance(const QString &key, const QVariant &value)
{
	if (!applyAppearance(key, value))
		return report(Status{Error{"config_invalid", "That appearance setting is not valid.", {}}});
	if (persistReady_ && !shutDown_)
		saveAppDoc();
	emit appearanceChanged();
	report({});
}

void StudioController::readSystemAppearance()
{
	HIGHCONTRASTW hc{sizeof(HIGHCONTRASTW), 0, nullptr};
	const bool contrast = SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0) && (hc.dwFlags & HCF_HIGHCONTRASTON);
	BOOL animations = TRUE;
	SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animations, 0);
	const QSettings personalize("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", QSettings::NativeFormat);
	const QVariantMap before = appearance_;
	appearance_["systemHighContrast"] = contrast;
	appearance_["systemReducedMotion"] = !animations;
	appearance_["systemReducedTransparency"] = personalize.value("EnableTransparency", 1).toInt() == 0;
	appearance_["systemTextScale"] = qBound(100, QSettings("HKEY_CURRENT_USER\\Software\\Microsoft\\Accessibility", QSettings::NativeFormat).value("TextScaleFactor", 100).toInt(), 225);
	if (appearance_ != before)
		emit appearanceChanged();
}

void StudioController::setGpuAdapter(int index)
{
	bool listed = false;
	for (const QVariant &c : gpu_["choices"].toList())
		listed |= c.toMap()["value"].toInt() == index;
	if (!listed)
		return report(Status{Error{"config_invalid", "That graphics adapter is not available.", {}}});
	gpu_["saved"] = index;
	gpu_["restartNeeded"] = index != gpu_["active"].toInt();
	if (persistReady_ && !shutDown_)
		saveAppDoc();
	emit gpuChanged();
	report({});
}

QString StudioController::captureStatus(const QString &itemId)
{
	if (!studio_)
		return {};
	for (const SceneInfo &sc : studio_->scenes())
		for (const ItemInfo &i : sc.items)
			if (i.id == getup::obs::horizontalOf(itemId.toStdString()))
				for (const SourceInfo &src : studio_->sources())
					if (src.id == i.sourceId) {
						static const char *const kinds[] = {"monitor_capture", "display_capture", "window_capture", "game_capture", "dshow_input"};
						if (std::find(std::begin(kinds), std::end(kinds), src.typeId) == std::end(kinds))
							return {};
						switch (captureHealth(*studio_, src.id)) {
						case CaptureHealth::Producing: return "producing";
						case CaptureHealth::NoFrames: return "waiting";
						default: return "inactive";
						}
					}
	return {};
}

void StudioController::startVirtualCam()
{
	if (!virtualCam_)
		return;
	report(virtualCam_->start());
	vcamTimer_.start();
	pollVirtualCam();
	if (vcam_["state"] == "running" && !vcam_["installed"].toBool()) { // it runs, but nobody can see it yet: say how to fix that
		message_ = "The virtual camera is on, but its Windows driver is not registered, so other programs cannot see it. Run virtualcam-install.bat (next to GetUp.exe, in core\\win-dshow\\data) once as administrator.";
		emit stateChanged();
	}
}

void StudioController::stopVirtualCam()
{
	if (!virtualCam_)
		return;
	report(virtualCam_->stop());
	pollVirtualCam();
}

void StudioController::pollReplay()
{
	if (!replayBuffer_)
		return;
	const ReplayInfo i = replayBuffer_->info();
	static const char *names[] = {"idle", "starting", "buffering", "stopping"};
	const QVariantMap before = replay_;
	const QString was = before.value("state").toString(), file = QDir::toNativeSeparators(QString::fromStdWString(i.lastSaved.wstring()));
	replay_ = {{"state", names[int(i.state)]},
		   {"buffered", i.buffered},
		   {"saving", i.saving},
		   {"saved", i.saved},
		   {"failed", i.failed},
		   {"lastSaved", file},
		   {"lastSeconds", i.lastSeconds},
		   {"error", QString::fromStdString(i.lastError)}};
	if (i.saved > before.value("saved").toInt()) { // saves run one at a time and each request polls, so none is skipped
		clips_.removeIf([&](const QVariant &v) { return v.toMap()["path"].toString() == file; }); // a deleted replay whose name is free again
		clips_.prepend(QVariantMap{{"path", file}, {"created", QDateTime::currentDateTimeUtc().toString(Qt::ISODate)}, {"seconds", i.lastSeconds}, {"bytes", double(QFileInfo(file).size())}});
		refreshClips();
		saveClips();
	}
	if (i.failed > before.value("failed").toInt()) {
		message_ = QString::fromStdString(i.saveError);
		emit stateChanged();
	}
	if (i.state == ReplayState::Idle) {
		replayTimer_.stop();
		if (was != "idle" && !i.lastError.empty()) {
			message_ = QString::fromStdString(i.lastError);
			emit stateChanged();
		}
	}
	emit replayChanged();
}

void StudioController::pollStream()
{
	if (destinations_.empty())
		return;
	static const char *names[] = {"idle", "connecting", "live", "reconnecting", "stopping"};
	static const int rank[] = {0, 2, 4, 3, 1};
	const QStringList called = destinationNames();
	const bool several = destinations_.size() > 1;
	QStringList active, on, off, say;
	bool connecting = false, failed = false, onlyTest = true;
	int first = -1;
	for (size_t n = 0; n < destinations_.size(); ++n) {
		Destination &d = destinations_[n];
		const StreamInfo i = d.streamer->info();
		const bool idle = i.state == StreamState::Idle, sending = i.state == StreamState::Live || i.state == StreamState::Reconnecting;
		const QString was = d.status["state"].toString(), name = called[int(n)], error = QString::fromStdString(i.lastError);
		const QString why = several ? name + ": " + error : error;
		const int s = int(i.seconds);
		const QString clock = QString::asprintf("%02d:%02d:%02d", s / 3600, s / 60 % 60, s % 60);
		d.status = {{"state", names[int(i.state)]},
			    {"seconds", i.seconds},
			    {"bytes", qulonglong(i.bytes)},
			    {"kbps", i.kbps},
			    {"frames", i.frames},
			    {"dropped", i.droppedFrames},
			    {"congestion", double(i.congestion)},
			    {"reconnects", i.reconnects},
			    {"attempt", i.attempt},
			    {"cancelling", i.cancelling},
			    {"error", error},
			    {"host", name},
			    {"outcome", !idle ? "" : !error.isEmpty() ? "failed" : was == "idle" ? d.status["outcome"].toString() : i.seconds > 0 ? "ended" : ""}};
		// "Sending", not "live": GetUp knows that the server takes the stream, not that the channel is public.
		d.status["text"] = i.cancelling ? QString("Cancelling the connection, up to 30 s")
				 : i.state == StreamState::Connecting ? QString("Connecting")
				 : i.state == StreamState::Live ? (d.test && !several ? "SENDING A TEST " : "SENDING ") + clock // with several, the name says it
				 : i.state == StreamState::Reconnecting ? QString("Reconnecting, try %1 of %2").arg(i.attempt).arg(streamSettings_["retries"].toInt())
				 : i.state == StreamState::Stopping ? "Ending " + clock
				 : d.status["outcome"] == "failed" ? "Failed. " + error
				 : d.status["outcome"] == "ended" ? "Ended after " + clock : QString();
		if (!idle)
			active << name;
		failed |= d.status["outcome"] == "failed";
		if (first < 0 || rank[int(i.state)] > rank[first])
			first = int(i.state), streaming_ = d.status;
		if (starting_.contains(d.id)) {
			connecting |= i.state == StreamState::Connecting;
			if (sending)
				on << name, onlyTest &= d.test;
			else if (idle && !error.isEmpty())
				off << why;
		} else if (idle && was != "idle") {
			if (!error.isEmpty()) // it died on its own
				say << why;
			else if (i.seconds > 0)
				say << QString("The stream%1 ended after %2, %3 frames dropped.").arg(several ? " to " + name : QString(), clock, QString::number(i.droppedFrames));
		}
	}
	const QLocale english(QLocale::English);
	if (!active.isEmpty())
		streaming_["host"] = english.createSeparatedList(active);
	if (failed)
		streaming_["outcome"] = "failed";
	if (first == int(StreamState::Idle))
		streamTimer_.stop();
	if (!starting_.isEmpty() && !connecting) { // the result of the start, once every destination has one
		starting_.clear();
		if (!on.isEmpty() && (streamPlan_["fit"] == "tight" || streamPlan_["fit"] == "no"))
			say << streamPlan_["uploadText"].toString();
		if (!on.isEmpty() && onlyTest)
			say.prepend("GetUp is sending a test to Twitch, which does not show it to viewers. Twitch Inspector tells how it arrives.");
		else if (!on.isEmpty())
			say.prepend("GetUp is sending to " + english.createSeparatedList(on) + (on.size() == 1 ? ". Check on its page that your channel is live." : ". Check on their pages that your channels are live."));
		say << off;
	}
	publishDestinations();
	publishStreamPlan();
	if (!say.isEmpty()) {
		message_ = say.join(" ");
		emit stateChanged();
	}
	emit streamChanged();
}

// What the user calls each one: the name they gave it, or its service or server; numbered when two are alike.
QStringList StudioController::destinationNames() const
{
	QStringList names;
	for (const Destination &d : destinations_) {
		QString base = !d.name.isEmpty() ? d.name : !d.service.isEmpty() ? QString::fromStdString(getup::serviceName(d.service.toStdString())) : QString::fromStdString(streamServerHost(d.server.toStdString()));
		if (base.isEmpty())
			base = "New destination";
		if (d.test)
			base += " (test)";
		QString name = base;
		for (int n = 2; names.contains(name); ++n)
			name = base + " " + QString::number(n);
		names << name;
	}
	return names;
}

void StudioController::publishDestinations()
{
	const QStringList names = destinationNames();
	destinationList_.clear();
	for (size_t n = 0; n < destinations_.size(); ++n) {
		const Destination &d = destinations_[n];
		QVariantMap m = d.status;
		m.insert({{"id", d.id}, {"name", names[int(n)]}, {"enabled", d.enabled}, {"selected", n == selectedDestination_}, {"problem", d.problem}, {"test", d.test}, {"vertical", d.vertical}});
		destinationList_.append(m);
	}
}

// An estimate: it adds up what the streams send and counts the encodings. It cannot promise what the connection or the encoders will take.
void StudioController::publishStreamPlan()
{
	const QStringList names = destinationNames();
	const QLocale english(QLocale::English);
	const bool idle = streaming_["state"] == "idle";
	struct Encoding { std::string settings; int kbps; QStringList names; bool vertical; };
	std::vector<Encoding> encodings;
	std::vector<const Destination *> going;
	QVariantList unready;
	QStringList gets[2]; // who gets the horizontal and who the vertical picture
	int kbps = 0, audio = 0;
	double now = 0;
	for (size_t n = 0; n < destinations_.size(); ++n) {
		const Destination &d = destinations_[n];
		const bool on = d.status["state"] != "idle";
		if (!d.enabled && !on)
			continue;
		if (on || d.vertical || d.problem.isEmpty())
			gets[d.vertical] << names[int(n)];
		if (!on && !d.problem.isEmpty()) {
			unready.append(QVariantMap{{"id", d.id}, {"name", names[int(n)]}, {"problem", d.problem}});
			continue;
		}
		going.push_back(&d);
		kbps += d.profile.videoKbps + d.profile.audioKbps;
		audio += d.profile.audioKbps;
		now += d.status["kbps"].toDouble();
		auto same = std::find_if(encodings.begin(), encodings.end(), [&](const Encoding &e) { return e.settings == d.profile.encoding; });
		if (same == encodings.end())
			same = encodings.insert(same, {d.profile.encoding, d.profile.videoKbps, {}, d.vertical});
		same->names << names[int(n)];
	}
	const int count = int(going.size()), upload = streamSettings_["uploadMbps"].toInt();
	const double share = upload ? kbps / (upload * 1000.0) : 0;
	const QString fit = !upload || !count ? "unknown" : share > 1 ? "no" : share > kUploadShare ? "tight" : "yes";
	auto mbps = [](double v) { return QString::number(v, 'f', 1); };

	QString uploadText;
	if (count) {
		const QString who = count == 1 ? QString("The stream sends") : QString("%1 streams send").arg(count), them = count == 1 ? "it" : "them", percent = QString::number(qRound(share * 100)) + "%";
		if (fit == "unknown")
			uploadText = who + QString(" %1 Mbps. Your upload should be at least %2 Mbps, so that a bad moment does not cut %3.").arg(mbps(kbps / 1000.0), mbps(kbps / 1000.0 / kUploadShare), them);
		else if (fit == "no")
			uploadText = who + QString(" %1 Mbps and your upload is %2 Mbps. That does not fit: expect dropped frames and cuts.").arg(mbps(kbps / 1000.0), QString::number(upload));
		else
			uploadText = who + QString(" %1 of your %2 Mbps of upload (%3). ").arg(mbps(kbps / 1000.0), QString::number(upload), percent) +
				     (fit == "yes" ? "There is room for bad moments." : "Over 75% leaves little room: a bad moment drops frames.");
	}
	// libobs hands each frame to the encoders that use the processor one after the other, in one thread: they share the time of a frame,
	// however many cores there are. Measured here at 1080p60 with a recording: with the computer busy, one x264 for the streams skipped 0.2% to 5% of the frames and two 43%; with it free, none.
	const bool crowded = encodings.size() > 1 && streamSettings_["videoEncoder"] == "obs_x264";
	QString encodingText;
	if (encodings.size() == 1) {
		encodingText = count == 1 ? "Your computer encodes the picture once." : "Your computer encodes the picture once, for all of them.";
	} else if (!encodings.empty()) {
		QStringList each;
		for (const Encoding &e : encodings)
			each << QString(e.vertical ? "%1 kbps, vertical, for %2" : "%1 kbps for %2").arg(e.kbps).arg(english.createSeparatedList(e.names));
		encodingText = QString("Your computer encodes the picture %1 times: %2.").arg(encodings.size()).arg(each.join("; "));
	}
	// What a recording and the replays take from the streams, for each format that is recorded. Both formats record two files, and the replays are of the horizontal one.
	const QString files = recSettings_.value("picture").toString();
	const bool sameQuality = recSettings_["quality"] == "stream", two = files == "both" && studio_->vertical();
	const Destination *recorded = nullptr;
	QStringList from, added;
	for (bool tall : {false, true}) {
		if (files != "both" && tall != (files == "vertical"))
			continue;
		gets[tall] << "the recording";
		const Destination *d = recordedStream(tall);
		if (!d || (tall && !studio_->vertical()))
			continue;
		recorded = recorded ? recorded : d;
		from << QString("%1, %2 and %3 kbps").arg(names[int(d - destinations_.data())]).arg(d->profile.videoKbps).arg(d->profile.audioKbps);
		if (d->vertical != tall || std::find(going.begin(), going.end(), d) == going.end())
			added << (tall ? "vertical" : "horizontal");
	}
	if (!encodings.empty())
		encodingText += !sameQuality || !recorded ? (two ? " A recording adds two, and the replay buffer one." : " A recording and the replay buffer add one each.")
				: !added.isEmpty() ? QString(two ? " A recording adds one, for the %1 picture." : " A recording and the replay buffer add one, for the %1 picture.").arg(added.first())
				: encodings.size() == 1 ? " A recording and the replay buffer use it too."
				: from.size() > 1 ? " A recording and the replay buffer use them too."
						  : " A recording and the replay buffer use the one of " + names[int(recorded - destinations_.data())] + ".";
	from.removeDuplicates();
	const QString recordText = from.isEmpty() ? QString("Takes the quality of the stream.")
				 : from.size() == 1 ? "Takes the quality of " + from[0] + "."
						    : "Takes the quality of " + from[0] + ", for the horizontal file, and of " + from[1] + ", for the vertical one.";
	const QString formatsText = gets[1].isEmpty() ? QString("Nothing uses the vertical picture yet. Choose it for a destination in Settings, Stream, or for the recording in Settings, Output.")
				  : (gets[0].isEmpty() ? QString() : "Horizontal goes to " + english.createSeparatedList(gets[0]) + ". ") + "Vertical goes to " + english.createSeparatedList(gets[1]) + ".";
	if (crowded)
		encodingText += " With x264 they take turns on the processor, and it skips the frames that do not get through all of them in time. The encoder of a graphics card, if you have one, avoids that.";
	const bool alsoFile = !sameQuality && recSettings_["videoEncoder"].toString().startsWith("obs_qsv");
	if ((encodings.size() > 1 || alsoFile) && streamSettings_["videoEncoder"].toString().startsWith("obs_qsv")) // it takes that long to open its next encoder: ADR-0003
		encodingText += QString(" With QuickSync, one that starts later stops the picture of the others for a second or two: go live with all the destinations at once%1.").arg(alsoFile ? ", and record with the quality of the stream" : "");

	int one = 0; // with it all that get the same picture share one encoding, if their settings then really end up the same
	if (idle) {
		std::set<std::string> then;
		size_t formats = 0;
		for (bool tall : {false, true}) {
			int many = 0, least = 100000;
			for (const Encoding &e : encodings)
				if (e.vertical == tall)
					++many, least = std::min(least, e.kbps);
			formats += many > 0;
			if (many > 1)
				one = one ? std::min(one, least) : least;
		}
		for (const Destination *d : going)
			if (one)
				then.insert(checkStreamProfile(streamConfig(*d, one)).encoding);
		if (then.size() != formats)
			one = 0;
	}
	streamPlan_ = {{"count", count}, {"kbps", kbps}, {"share", share}, {"fit", fit}, {"uploadText", uploadText}, {"encodings", int(encodings.size())}, {"crowded", crowded}, {"encodingText", encodingText},
		       {"unready", unready}, {"oneKbps", one}, {"fitKbps", idle && (fit == "tight" || fit == "no") ? videoKbpsThatFits(upload, count, audio) : 0},
		       {"recordText", recordText}, {"recordAudioKbps", recorded ? recorded->profile.audioKbps : 0}, {"formatsText", formatsText},
		       {"loadText", ""}, {"skipped", 0}, {"overloaded", false}};

	// What the platform of the selected one asks for, and what the rules of Twitch ask for when others get the stream too.
	const Destination &me = destination(), *twitch = nullptr, *best = nullptr;
	for (const Destination *d : going) {
		if (d->service == getup::kTwitch && !d->test)
			twitch = !twitch || d->profile.videoKbps < twitch->profile.videoKbps ? d : twitch;
		else if (!d->test && (!best || d->profile.videoKbps > best->profile.videoKbps))
			best = d;
	}
	const bool worse = twitch && best && best->profile.videoKbps > twitch->profile.videoKbps;
	streamPlan_["twitchWorse"] = worse;
	streamPlan_["twitchText"] = !twitch || !best ? QString()
				  : worse ? QString("%1 gets %2 kbps and %3 gets %4. The rules of Twitch ask you not to give its viewers a worse picture than others.").arg(names[int(best - destinations_.data())]).arg(best->profile.videoKbps).arg(names[int(twitch - destinations_.data())]).arg(twitch->profile.videoKbps)
					  : QString("Twitch lets you stream to other places too, if its viewers do not get a worse picture and you do not send them there. An exclusivity agreement with Twitch can forbid it.");
	const int width = me.vertical ? getup::obs::kVerticalWidth : videoSettings_["width"].toInt(), height = me.vertical ? getup::obs::kVerticalHeight : videoSettings_["height"].toInt();
	const getup::BitrateAdvice guide = getup::bitrateAdvice(me.service.toStdString(), me.profile.h264, width, height, videoSettings_["fps"].toDouble());
	QString advice;
	int more = 0;
	if (guide.bestKbps) {
		const QString name = QString::fromStdString(getup::serviceName(me.service.toStdString())), picture = QString::fromStdString(guide.picture);
		advice = guide.tooBig ? QString("The guide of %1 ends at %2, with %3 kbps, and your picture is larger. Choose a smaller one in Settings, Video.").arg(name, picture).arg(guide.bestKbps)
		       : guide.leastKbps ? QString("%1 asks for at least %2 kbps for %3 and recommends %4.").arg(name).arg(guide.leastKbps).arg(picture).arg(guide.bestKbps)
					 : QString("%1 recommends %2 kbps for %3.").arg(name).arg(guide.bestKbps).arg(picture);
		if (me.profile.videoKbps)
			advice += QString(" You send %1.").arg(me.profile.videoKbps);
		if (guide.mostAudioKbps && me.profile.audioKbps > guide.mostAudioKbps)
			advice += QString(" It takes at most %1 kbps of sound and you send %2: lower it in Settings, Output, Audio.").arg(guide.mostAudioKbps).arg(me.profile.audioKbps);
		// A better one is offered only where it fits next to the others, and never above what Twitch gets at the same time.
		double room = upload * 1000 * kUploadShare - me.profile.audioKbps;
		int most = guide.bestKbps;
		for (const Destination &d : destinations_) {
			if (&d == &me || !d.enabled)
				continue;
			room -= d.profile.videoKbps + d.profile.audioKbps;
			if (d.service == getup::kTwitch && !d.test)
				most = std::min(most, d.profile.videoKbps);
		}
		more = std::min(most, int(room) / 100 * 100);
		if (!idle || !upload || !me.profile.videoKbps || more <= me.profile.videoKbps)
			more = 0;
	} else if (me.service == getup::kTikTok) {
		advice = QString("TikTok does not publish figures: use the ones that LIVE Center shows you. It gets the %1 picture, %2x%3.%4").arg(width > height ? "horizontal" : "vertical").arg(width).arg(height)
				 .arg(width > height ? " To fill the screen of a phone, choose Vertical in Picture." : "");
	}
	streamPlan_["adviceText"] = advice;
	streamPlan_["adviceLow"] = guide.tooBig || (guide.mostAudioKbps && me.profile.audioKbps > guide.mostAudioKbps) || (me.profile.videoKbps && me.profile.videoKbps < guide.leastKbps);
	streamPlan_["moreKbps"] = more;
	if (idle)
		return;
	const ObsRuntime::Load l = runtime_->load();
	const int frames = int(l.frames - loadBefore_.frames), late = int(l.late - loadBefore_.late), skipped = int(l.skipped - loadBefore_.skipped);
	streamPlan_["skipped"] = late + skipped;
	streamPlan_["overloaded"] = frames > 0 && late + skipped > frames / 100;
	streamPlan_["loadText"] = QString("Sending %1 Mbps now. Drawing a frame takes %2 of the %3 ms there are. ").arg(mbps(now / 1000), mbps(l.frameMs), mbps(l.budgetMs)) +
				  (late + skipped == 0 ? QString("No frame was skipped.")
							: QString("Of %1 frames, %2 were skipped because the encoder did not keep up and %3 because the graphics card did not.").arg(frames).arg(skipped).arg(late));
	QString cure;
	if (skipped > frames / 100) {
		const bool ownFile = recSettings_["quality"] == "own" && (recording_.value("state", "idle") != "idle" || replay_.value("state", "idle") != "idle");
		cure = QString(" The picture stutters. After the stream, choose the encoder of a graphics card, one bitrate for all%1 or a smaller picture.").arg(ownFile ? ", the quality of the stream for the recording" : "");
	} else if (late > frames / 100) {
		cure = QString(" The picture stutters.%1 A smaller picture or fewer frames per second help too.").arg(appearance_["preview"].toBool() ? " Turn the preview off to give the graphics card less to draw." : "");
	}
	streamPlan_["loadText"] = streamPlan_["loadText"].toString() + cure;
}

QVariantMap StudioController::stats()
{
	if (!studio_)
		return {};
	const ObsRuntime::Load l = runtime_->load();
	const bool running = recording_.value("state", "idle") != "idle" || replay_.value("state", "idle") != "idle" || streaming_.value("state", "idle") != "idle";
	if (!running)
		statsBefore_ = l;
	const int lost = int(l.late - statsBefore_.late) + int(l.skipped - statsBefore_.skipped);

	auto ticks = [](const FILETIME &t) { return quint64(t.dwHighDateTime) << 32 | t.dwLowDateTime; };
	FILETIME idle{}, kernel{}, user{}, made{}, ended{}, ownKernel{}, ownUser{};
	GetSystemTimes(&idle, &kernel, &user); // kernel has idle in it
	GetProcessTimes(GetCurrentProcess(), &made, &ended, &ownKernel, &ownUser);
	const quint64 now[3] = {ticks(kernel) + ticks(user), ticks(idle), ticks(ownKernel) + ticks(ownUser)};
	const double all = double(now[0] - cpuBefore_[0]);
	const bool compared = cpuBefore_[0] != 0 && all > 0;
	const double cpu = compared ? 100 * (1 - double(now[1] - cpuBefore_[1]) / all) : -1, ownCpu = compared ? 100 * double(now[2] - cpuBefore_[2]) / all : -1;
	std::copy(std::begin(now), std::end(now), cpuBefore_);

	PROCESS_MEMORY_COUNTERS_EX memory{};
	GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&memory), sizeof(memory));

	// Only a disk of this computer is asked while nothing is being recorded: a network folder can take seconds to answer.
	double freeGb = -1;
	const std::wstring dir = recSettings_["directory"].toString().toStdWString(), drive = dir.substr(0, 3);
	ULARGE_INTEGER left{};
	if (recording_.value("state", "idle") != "idle")
		freeGb = recording_["freeBytes"].toDouble() / 1073741824;
	else if (GetDriveTypeW(drive.c_str()) == DRIVE_FIXED && (GetDiskFreeSpaceExW(dir.c_str(), &left, nullptr, nullptr) || GetDiskFreeSpaceExW(drive.c_str(), &left, nullptr, nullptr)))
		freeGb = double(left.QuadPart) / 1073741824;

	return {{"fps", l.fps}, {"targetFps", l.budgetMs > 0 ? 1000 / l.budgetMs : 0}, {"frameMs", l.frameMs}, {"budgetMs", l.budgetMs}, {"cpu", cpu}, {"ownCpu", ownCpu},
		{"memoryMb", double(memory.PrivateUsage) / 1048576}, {"freeGb", freeGb}, {"lost", running ? std::max(0, lost) : -1}, {"frames", int(l.frames - statsBefore_.frames)}};
}

// A key is never copied into streamSettings_: QML only learns whether one is set.
void StudioController::publishStreamSettings()
{
	const Destination &d = destination();
	std::string keyPage;
	streamServers_.clear();
	if (!d.service.isEmpty())
		for (const ServerOption &o : listStreamServers(d.service.toStdString(), &keyPage))
			streamServers_.append(QVariantMap{{"label", QString::fromStdString(o.label)}, {"value", QString::fromStdString(o.url)}});
	const bool custom = getup::typedServer(d.service.toStdString());
	streamSettings_["name"] = d.name;
	streamSettings_["service"] = d.service;
	streamSettings_["serviceName"] = QString::fromStdString(getup::serviceName(d.service.toStdString()));
	streamSettings_["typedServer"] = custom;
	streamSettings_["keyPage"] = QString::fromStdString(keyPage);
	streamSettings_["test"] = d.test;
	streamSettings_["picture"] = d.vertical ? "vertical" : "horizontal";
	streamSettings_["server"] = custom ? d.server.section('?', 0, 0) : d.server;
	streamSettings_["serverHidden"] = custom && d.server.contains('?');
	streamSettings_["destination"] = d.service.isEmpty() ? QString::fromStdString(streamServerHost(d.server.toStdString())) : d.service;
	streamSettings_["hasKey"] = !d.key.isEmpty();
	streamSettings_["ownBitrate"] = d.ownKbps;
	streamSettings_["warning"] = QString::fromStdString(streamServerWarning(streamTarget(streamConfig(d)).server));
	if (destinations_.size() == 1)
		destinations_.front().enabled = true; // its tick is not on the screen
	QStringList notes;
	for (Destination &each : destinations_) {
		const StreamConfig c = streamConfig(each);
		each.problem = problemOf(each);
		each.profile = checkStreamProfile(c);
		const QString note = QString::fromStdString(each.profile.error.empty() ? each.profile.note : each.profile.error);
		if (!note.isEmpty() && !notes.contains(note))
			notes << note;
	}
	streamSettings_["profileWarning"] = notes.join(" ");
	publishDestinations();
	publishStreamPlan();
	emit recordingChanged(); // its settings tell the memory of a replay, which may follow the stream
}

QString StudioController::problemOf(const Destination &d) const
{
	if (d.vertical && !studio_->vertical())
		return "The vertical format is off. Turn it on under the preview, or choose Horizontal in Picture.";
	return QString::fromStdString(checkStreamConfig(streamConfig(d)).error.message);
}

// The stream that a recording and the replays copy when they take its quality: one with the same picture, which is then encoded once, before
// the others; of them the best of those that run, or else of the ones that would start with Go live.
const StudioController::Destination *StudioController::recordedStream(bool vertical) const
{
	auto rank = [vertical](const Destination &d) {
		const bool runs = d.status.value("state", "idle") != "idle", ready = d.enabled && d.problem.isEmpty();
		return std::tuple(d.vertical == vertical && (runs || ready), runs, ready, d.profile.videoKbps);
	};
	const Destination *best = nullptr;
	for (const Destination &d : destinations_)
		if (!best || rank(d) > rank(*best))
			best = &d;
	return best;
}

std::shared_ptr<const StreamConfig> StudioController::recordingStream(bool vertical) const
{
	const Destination *d = recSettings_["quality"] == "stream" ? recordedStream(vertical) : nullptr;
	if (!d)
		return {};
	StreamConfig c = streamConfig(*d);
	c.key.clear(); // not needed for the encoders
	c.canvas = vertical ? studio_->verticalCanvas() : nullptr; // it can be a stream of the other picture
	return std::make_shared<const StreamConfig>(std::move(c));
}

StreamConfig StudioController::streamConfig(const Destination &d, int mostKbps) const
{
	StreamConfig c;
	c.service = d.service.toStdString();
	c.server = d.server.trimmed().toStdString();
	c.key = d.key.toStdString();
	c.videoEncoderId = streamSettings_["videoEncoder"].toString().toStdString();
	c.audioEncoderId = streamSettings_["audioEncoder"].toString().toStdString();
	c.videoBitrateKbps = std::min(mostKbps, d.ownKbps ? d.ownKbps : streamSettings_["videoBitrate"].toInt());
	c.audioBitrateKbps = streamSettings_["audioBitrate"].toInt();
	c.delaySec = streamSettings_["delay"].toInt();
	c.reconnectRetries = streamSettings_["retries"].toInt();
	c.bandwidthTest = d.test;
	c.canvas = d.vertical ? studio_->verticalCanvas() : nullptr;
	return c;
}

// Checks all of them before the first one starts, so that a mistake in one never leaves half of them on the air. From there each is on its own.
void StudioController::startDestinations(const std::vector<Destination *> &go)
{
	const QStringList names = destinationNames();
	const bool several = destinations_.size() > 1;
	QStringList wrong;
	for (const Destination *d : go)
		if (const QString problem = problemOf(*d); !problem.isEmpty())
			wrong << (several ? names[int(d - destinations_.data())] + ": " : QString()) + problem;
	if (!wrong.isEmpty() && go.size() > 1)
		wrong = QStringList{"No stream was started."} + wrong + QStringList{"Correct it or untick it in Settings, Stream."};
	if (!wrong.isEmpty())
		return report(Status{Error{"stream_not_ready", wrong.join(" ").toStdString(), {}}});
	report({});
	if (streaming_["state"] == "idle")
		loadBefore_ = runtime_->load();
	std::vector<OpenEncoders> open; // all of them, before the first one sends
	for (const Destination *d : go)
		if (go.size() > 1)
			open.push_back(openStreamEncoders(streamConfig(*d)));
	for (Destination *d : go) {
		(void)d->streamer->start(streamConfig(*d)); // a failure is in its info() and told with the result
		starting_ << d->id;
	}
	streamTimer_.start();
	pollStream();
}

void StudioController::startStreaming(bool withoutUnready)
{
	if (destinations_.empty())
		return;
	std::vector<Destination *> go;
	for (Destination &d : destinations_)
		if (d.enabled && !d.streamer->active() && !(withoutUnready && !d.problem.isEmpty()))
			go.push_back(&d);
	if (go.empty())
		return report(Status{Error{"no_destination", "Turn on at least one destination in Settings, Stream.", {}}});
	startDestinations(go);
}

void StudioController::limitStreams(int kbps)
{
	if (destinations_.empty())
		return;
	if (streaming_["state"] != "idle")
		return report(Status{Error{"streaming_active", "Stop the stream before changing its settings.", {}}});
	const Status s = applyStreamSetting("videoBitrate", std::min(kbps, streamSettings_["videoBitrate"].toInt()));
	if (!s.ok())
		return report(s);
	for (Destination &d : destinations_)
		if (d.ownKbps && (d.ownKbps = std::min(kbps, d.ownKbps)) == streamSettings_["videoBitrate"].toInt())
			d.ownKbps = 0;
	publishStreamSettings();
	report({});
	emit streamChanged();
	emit streamSettingsChanged();
	markDirty();
}

void StudioController::startDestination(const QString &id)
{
	if (Destination *d = findDestination(id); d && !d->streamer->active())
		startDestinations({d});
}

void StudioController::stopStreaming()
{
	for (Destination &d : destinations_)
		if (d.streamer->active())
			(void)d.streamer->stop();
	report({});
	pollStream();
}

void StudioController::stopDestination(const QString &id)
{
	Destination *d = findDestination(id);
	if (!d || !d->streamer->active())
		return;
	report(d->streamer->stop());
	pollStream();
}

StudioController::Destination *StudioController::findDestination(const QString &id)
{
	for (Destination &d : destinations_)
		if (d.id == id)
			return &d;
	return nullptr;
}

StudioController::Destination &StudioController::newDestination(const QString &id)
{
	Destination &d = destinations_.emplace_back();
	d.id = id;
	d.status = idleStream();
	d.streamer = std::make_unique<Streamer>(*runtime_);
	return d;
}

void StudioController::addDestination()
{
	if (destinations_.empty())
		return;
	newDestination(QUuid::createUuid().toString(QUuid::Id128).left(12)); // short: a vault reference holds it and the profile's id
	selectedDestination_ = destinations_.size() - 1;
	publishStreamSettings();
	report({});
	emit streamChanged();
	emit streamSettingsChanged();
	markDirty();
	saveNow(); // its id is in the profile before its key is in the vault
}

void StudioController::removeDestination(const QString &id)
{
	Destination *d = findDestination(id);
	if (!d)
		return;
	if (d->streamer->active())
		return report(Status{Error{"streaming_active", "Stop the stream to this destination before removing it.", {}}});
	if (destinations_.size() == 1)
		return report(Status{Error{"last_destination", "The last destination cannot be removed.", {}}});
	const size_t at = size_t(d - destinations_.data());
	destinations_.erase(destinations_.begin() + ptrdiff_t(at));
	if (selectedDestination_ > at || selectedDestination_ == destinations_.size())
		--selectedDestination_;
	starting_.removeAll(id);
	publishStreamSettings();
	report({});
	pollStream(); // a failure of the removed one is no longer worth a warning
	emit streamSettingsChanged();
	markDirty();
	saveNow();
	forgetSecrets(id);
}

void StudioController::selectDestination(const QString &id)
{
	const Destination *d = findDestination(id);
	if (!d)
		return;
	selectedDestination_ = size_t(d - destinations_.data());
	publishStreamSettings();
	emit streamChanged();
	emit streamSettingsChanged();
}

void StudioController::enableDestination(const QString &id, bool on)
{
	Destination *d = findDestination(id);
	if (!d || d->enabled == on)
		return;
	d->enabled = on;
	publishStreamSettings();
	emit streamChanged();
	markDirty();
}

namespace {
struct Fps { const char *key; uint32_t num, den; };
const Fps kFps[] = {{"24", 24, 1}, {"25", 25, 1}, {"29.97", 30000, 1001}, {"30", 30, 1}, {"50", 50, 1}, {"59.94", 60000, 1001}, {"60", 60, 1}};
const Fps *fpsFor(const QString &key)
{
	for (const Fps &f : kFps)
		if (key == f.key)
			return &f;
	return nullptr;
}
} // namespace

QVariantList StudioController::videoFpsChoices() const
{
	QVariantList out;
	for (const Fps &f : kFps)
		out.append(QVariantMap{{"label", QString(f.key) + " fps"}, {"value", f.key}});
	return out;
}

// Validates the whole set, applies it to the engine in one reset (refused while an output runs) and only then records it.
Status StudioController::applyVideo(const QVariantMap &next)
{
	const Fps *f = fpsFor(next["fps"].toString());
	if (!f)
		return Status{Error{"config_invalid", "Choose one of the listed frame rates.", {}}};
	bool okW = false, okH = false;
	const int w = next["width"].toInt(&okW), h = next["height"].toInt(&okH);
	if (!okW || !okH)
		return Status{Error{"config_invalid", "Enter a whole number of pixels.", {}}};
	if (runtime_) {
		releaseVertical(); // until the refresh that follows
		const Error e = runtime_->resetVideo(uint32_t(w), uint32_t(h), f->num, f->den);
		if (!e.code.empty())
			return Status{e};
	}
	videoSettings_ = {{"width", w}, {"height", h}, {"fps", next["fps"].toString()}};
	return studio_ ? studio_->videoChanged() : Status{};
}

Status StudioController::applyVideoSetting(const QString &key, const QVariant &value)
{
	QVariantMap next = videoSettings_;
	if (key == "size") { // "1080x1920": both sides in one reset (presets)
		const QStringList wh = value.toString().split('x');
		if (wh.size() != 2)
			return Status{Error{"config_invalid", "Use the form WIDTHxHEIGHT.", {}}};
		next["width"] = wh[0];
		next["height"] = wh[1];
	} else if (key == "width" || key == "height" || key == "fps") {
		next[key] = value;
	} else {
		return Status{Error{"config_invalid", "Unknown video setting.", {}}};
	}
	return applyVideo(next);
}

void StudioController::setVideoSetting(const QString &key, const QVariant &value)
{
	const Status s = applyVideoSetting(key, value);
	if (!s.ok())
		return report(s);
	report({});
	refresh(); // preview, item sizes and the saved collection follow the new canvas
	if (!destinations_.empty())
		publishStreamSettings(); // the bitrate that a platform recommends depends on it
	emit streamSettingsChanged();
	emit streamChanged();
	emit videoChanged();
	markDirty();
}

Status StudioController::applyStreamSetting(const QString &key, const QVariant &value)
{
	auto bad = [](const char *code, std::string msg) { return Status{Error{code, std::move(msg), {}}}; };
	auto knownEncoder = [&](const QVariantList &list, const QString &id) {
		for (const QVariant &e : list)
			if (e.toMap().value("id").toString() == id)
				return true;
		return false;
	};
	auto number = [&](int lo, int hi, int &out) {
		bool ok = false;
		const int n = value.toInt(&ok);
		if (!ok || n < lo || n > hi)
			return false;
		out = n;
		return true;
	};
	auto range = [&](int lo, int hi, const char *what) {
		return bad("config_invalid", QString("%1 must be a whole number from %2 to %3.").arg(what).arg(lo).arg(hi).toStdString());
	};
	int n = 0;
	Destination &d = destination();
	if (key == "name") {
		d.name = value.toString().simplified().left(40);
	} else if (key == "service") {
		const QString v = value.toString();
		if (!v.isEmpty() && !streamServices_.contains(v))
			return bad("service_unknown", "That streaming service is not in the list.");
		if (v == d.service)
			return {};
		if (d.service.isEmpty())
			d.customServer = d.server; // the custom address is kept while a preset is chosen
		d.service = v;
		d.test = false;
		d.server.clear();
		publishStreamSettings(); // fills streamServers_ for the new preset
		d.server = v.isEmpty() ? d.customServer : (streamServers_.isEmpty() ? QString() : streamServers_.first().toMap().value("value").toString());
	} else if (key == "test") {
		if (value.toBool() && d.service != getup::kTwitch)
			return bad("config_invalid", "Only Twitch has a test that nobody sees.");
		d.test = value.toBool();
	} else if (key == "picture") {
		if (value != "horizontal" && value != "vertical")
			return bad("config_invalid", "Choose the horizontal or the vertical picture.");
		d.vertical = value == "vertical";
	} else if (key == "server") {
		const QString v = value.toString().trimmed();
		static const QRegularExpression signIn("^[^/]*//[^/?#]*@");
		if (signIn.match(v).hasMatch()) // the RTMP module cannot use them, and the address is saved as plain text
			return bad("server_invalid", "Enter the address without a user name and password. Only the stream key is supported.");
		d.server = v;
	} else if (key == "key") {
		d.key = value.toString().trimmed(); // "" clears it
	} else if (key == "videoEncoder" || key == "audioEncoder") {
		if (!knownEncoder(key == "videoEncoder" ? videoEncoders_ : audioEncoders_, value.toString()))
			return bad("encoder_unsupported", "That encoder is not available on this computer.");
		streamSettings_[key] = value.toString();
	} else if (key == "videoBitrate") {
		if (!number(100, 100000, n)) return range(100, 100000, "Video bitrate");
		streamSettings_[key] = n;
	} else if (key == "ownBitrate") {
		if (value.toString() != "0" && !number(100, 100000, n)) return range(100, 100000, "Video bitrate");
		d.ownKbps = n;
	} else if (key == "uploadMbps") {
		if (!number(0, 10000, n)) return range(0, 10000, "Upload speed");
		streamSettings_[key] = n;
	} else if (key == "audioBitrate") {
		if (!number(32, 1024, n)) return range(32, 1024, "Audio bitrate");
		streamSettings_[key] = n;
	} else if (key == "delay") {
		if (!number(0, 900, n)) return range(0, 900, "Delay");
		streamSettings_[key] = n;
	} else if (key == "retries") {
		if (!number(0, 100, n)) return range(0, 100, "Retries");
		streamSettings_[key] = n;
	} else {
		return bad("config_invalid", "Unknown stream setting.");
	}
	publishStreamSettings();
	return {};
}

QString StudioController::revealStreamKey(QObject *window)
{
	if (destinations_.empty())
		return {};
	auto *w = qobject_cast<QWindow *>(window);
	if (w && SetWindowDisplayAffinity(reinterpret_cast<HWND>(w->winId()), WDA_EXCLUDEFROMCAPTURE))
		return destination().key;
	report(Status{Error{"reveal_failed", "Windows cannot keep this window out of screen captures, so the key stays hidden.", {}}});
	return {};
}

void StudioController::concealStreamKey(QObject *window)
{
	if (auto *w = qobject_cast<QWindow *>(window))
		SetWindowDisplayAffinity(reinterpret_cast<HWND>(w->winId()), WDA_NONE);
}

void StudioController::setStreamSetting(const QString &key, const QVariant &value)
{
	if (destinations_.empty())
		return;
	static const QStringList own{"name", "service", "server", "key", "ownBitrate", "test", "picture"};
	if (key != "uploadMbps" && (own.contains(key) ? destination().streamer->active() : streaming_["state"] != "idle"))
		return report(Status{Error{"streaming_active", "Stop the stream before changing its settings.", {}}});
	if (value == "vertical" && key == "picture" && !studio_->vertical())
		if (setVertical(true); !studio_->vertical())
			return; // it said why
	const Status s = applyStreamSetting(key, value);
	if (!s.ok())
		return report(s);
	if (key == "key" || key == "server")
		storeStreamSecrets(); // straight to the vault, not debounced: a key must not be lost to a crash
	report({});
	emit streamChanged();
	emit streamSettingsChanged();
	markDirty();
}

void StudioController::setAudioBalance(const QString &key, int percent)
{
	if (mixer_)
		reportAudio(mixer_->setBalance(key.toStdString(), float(percent) / 100.0f));
}

void StudioController::setAudioSync(const QString &key, int ms)
{
	if (mixer_)
		reportAudio(mixer_->setSyncMs(key.toStdString(), ms));
}

void StudioController::setAudioMonitor(const QString &key, const QString &mode)
{
	if (!mixer_)
		return;
	for (int i = 0; i < 3; ++i)
		if (mode == kMonitorNames[i])
			return reportAudio(mixer_->setMonitor(key.toStdString(), Monitor(i)));
	report(Status{Error{"config_invalid", "Unknown monitoring mode.", {}}});
}

void StudioController::publishAudio()
{
	QVariantMap now;
	bool capturing = false;
	if (mixer_)
		for (const StripInfo &i : mixer_->strips()) {
			static const char *states[] = {"off", "present", "missing"};
			now[QString::fromStdString(i.key)] = QVariantMap{{"label", QString::fromStdString(i.label)},
									  {"deviceId", QString::fromStdString(i.deviceId)},
									  {"state", states[int(i.state)]},
									  {"muted", i.muted},
									  {"volumeDb", double(i.volumeDb)},
									  {"tracks", i.tracks},
									  {"balance", qRound(i.balance * 100)},
									  {"syncMs", i.syncMs},
									  {"monitor", kMonitorNames[int(i.monitor)]}};
			capturing |= i.state != DeviceState::Off;
		}
	if (!capturing) { // nothing to meter: no timer wakeups, meters read silence
		audioTimer_.stop();
		if (!levels_.isEmpty()) {
			levels_.clear();
			emit audioLevelsChanged();
		}
	} else if (!audioTimer_.isActive()) {
		audioTimer_.start();
	}
	if (now != audio_) {
		audio_ = now;
		emit audioChanged();
	}
}

// shortcut: keeps polling at 30 Hz while the window is minimized (two atomics reads, ~0 cost); gate on visibility when DESIGN 8 meter budgets are measured.
void StudioController::pollAudio()
{
	if (!mixer_)
		return;
	if ((sinceDeviceCheckMs_ += audioTimer_.interval()) >= 2000) { // unplugging or plugging a device changes the state shown
		sinceDeviceCheckMs_ = 0;
		mixer_->checkDevices();
		publishAudio();
	}
	QVariantMap out;
	for (auto it = audio_.cbegin(); it != audio_.cend(); ++it) {
		if (it.value().toMap().value("state").toString() == "off")
			continue;
		const Levels l = mixer_->levels(it.key().toStdString());
		out[it.key()] = QVariantMap{{"magL", double(l.magnitudeDb[0])}, {"magR", double(l.magnitudeDb[1])},
					    {"peakL", double(l.peakDb[0])}, {"peakR", double(l.peakDb[1])},
					    {"channels", l.channels}, {"receiving", l.receiving}};
	}
	levels_ = out;
	emit audioLevelsChanged();
}

QVariantList StudioController::audioDevices(const QString &key)
{
	QVariantList out;
	if (!mixer_)
		return out;
	auto list = mixer_->devices(key.toStdString());
	if (!list) {
		message_ = QString::fromStdString(list.error.message);
		emit stateChanged();
		return out;
	}
	for (const AudioDevice &d : *list.value)
		out.append(QVariantMap{{"label", QString::fromStdString(d.label)}, {"value", QString::fromStdString(d.value)}});
	mixer_->checkDevices();
	publishAudio();
	return out;
}

void StudioController::reportAudio(const Status &s)
{
	markDirty();
	const QString m = QString::fromStdString(s.error.message);
	if (m != message_) {
		message_ = m;
		emit stateChanged();
	}
	publishAudio();
}

void StudioController::setAudioDevice(const QString &key, const QString &deviceId)
{
	if (!mixer_)
		return;
	reportAudio(mixer_->setDevice(key.toStdString(), deviceId.toStdString()));
}

void StudioController::setAudioMuted(const QString &key, bool muted)
{
	if (!mixer_)
		return;
	reportAudio(mixer_->setMuted(key.toStdString(), muted));
}

void StudioController::setAudioVolume(const QString &key, double db)
{
	if (!mixer_)
		return;
	reportAudio(mixer_->setVolumeDb(key.toStdString(), float(db)));
}

void StudioController::setAudioTracks(const QString &key, int mask)
{
	if (!mixer_)
		return;
	reportAudio(mixer_->setTracks(key.toStdString(), mask));
}

void StudioController::restartAudio(const QString &key)
{
	if (!mixer_)
		return;
	reportAudio(mixer_->restart(key.toStdString()));
}

// To every file that is being written. Without any, the recorder says that itself.
Status StudioController::eachRecording(const std::function<Status(Recorder &)> &act)
{
	Status first;
	bool any = false;
	for (auto &r : recorder_)
		if (r->active()) {
			any = true;
			if (Status s = act(*r); !s.ok() && first.ok())
				first = s;
		}
	return any ? first : act(*recorder_[0]);
}

void StudioController::startRecording()
{
	if (!recorder_[0])
		return;
	if (recorder_[0]->active() || recorder_[1]->active())
		return report(Status{Error{"already_recording", "A recording is already in progress.", {}}});
	const QString picture = recSettings_["picture"].toString();
	if (picture == "vertical" && !studio_->vertical())
		return report(Status{Error{"vertical_off", "The recording is set to vertical, and the vertical format is off. Turn it on under the preview, or choose Horizontal in Settings, Output, Recording.", {}}});
	recUsed_[0] = picture != "vertical";
	recUsed_[1] = picture != "horizontal" && studio_->vertical();
	RecorderConfig files[2], &c = files[0];
	const QString dir = recSettings_["directory"].toString();
	c.directory = std::filesystem::path(dir.toStdWString());
	c.filenameFormat = recSettings_["filenameFormat"].toString().toStdString();
	c.container = recSettings_["container"].toString().toStdString();
	c.tracks = recSettings_["tracks"].toInt();
	c.videoEncoderId = recSettings_["videoEncoder"].toString().toStdString();
	c.audioEncoderId = recSettings_["audioEncoder"].toString().toStdString();
	c.videoBitrateKbps = recSettings_["videoBitrate"].toInt();
	c.audioBitrateKbps = recSettings_["audioBitrate"].toInt();
	c.sameAsStream = recordingStream(false);
	files[1] = c;
	files[1].filenameFormat += " vertical";
	files[1].canvas = studio_->verticalCanvas();
	files[1].sameAsStream = recordingStream(true);
	// Only the default folder is created on demand; a mistyped custom folder must be reported, not created.
	if (dir == QDir::toNativeSeparators(QStandardPaths::writableLocation(QStandardPaths::MoviesLocation) + "/GetUp"))
		QDir().mkpath(dir);
	const int v = recUsed_[1];
	const Status s = recUsed_[0] && recUsed_[1] ? Recorder::startBoth(*recorder_[0], files[0], *recorder_[1], files[1]) : recorder_[v]->start(files[v]);
	report(s);
	if (s.ok() && picture == "both" && !recUsed_[1]) {
		message_ = "Only the horizontal picture is being recorded, because the vertical format is off.";
		emit stateChanged();
	}
	recTimer_.start();
	pollRecording();
}

void StudioController::stopRecording()
{
	if (!recorder_[0])
		return;
	report(eachRecording([](Recorder &r) { return r.stop(); }));
	pollRecording();
}

void StudioController::setRecordingPaused(bool paused)
{
	if (!recorder_[0])
		return;
	report(eachRecording([paused](Recorder &r) { return r.pause(paused); }));
	pollRecording();
}

void StudioController::convert(const std::vector<std::filesystem::path> &files)
{
	if (!remux_)
		return;
	Status first; // one refused file does not stop the others
	for (const auto &f : files)
		if (Status st = remux_->add(f); !st.ok() && first.ok())
			first = st;
	report(first);
	remuxTimer_.start();
	pollConversions();
}

void StudioController::convertToMp4(const QList<QUrl> &files)
{
	std::vector<std::filesystem::path> paths;
	for (const QUrl &u : files)
		paths.emplace_back(u.toLocalFile().toStdWString());
	convert(paths);
}

void StudioController::convertLastRecording()
{
	std::vector<std::filesystem::path> files;
	for (int v : {0, 1})
		if (recorder_[v] && recUsed_[v])
			files.push_back(recorder_[v]->info().path);
	convert(files);
}

void StudioController::cancelConversion(int id)
{
	if (!remux_)
		return;
	remux_->cancel(id);
	pollConversions();
}

void StudioController::clearConversions()
{
	if (!remux_)
		return;
	remux_->clearFinished();
	pollConversions();
}

void StudioController::pollConversions()
{
	static const char *names[] = {"queued", "working", "done", "failed", "cancelled"};
	QVariantList now;
	bool busy = false;
	for (const RemuxJob &j : remux_->jobs()) {
		busy |= j.state == RemuxState::Queued || j.state == RemuxState::Working;
		now.append(QVariantMap{{"id", j.id},
				       {"name", QString::fromStdWString(j.source.filename().wstring())},
				       {"url", QUrl::fromLocalFile(QString::fromStdWString(j.source.wstring()))},
				       {"target", QString::fromStdWString(j.target.filename().wstring())},
				       {"state", names[int(j.state)]},
				       {"percent", j.percent},
				       {"note", QString::fromStdString(j.note)}});
	}
	if (!busy)
		remuxTimer_.stop();
	if (now != conversions_) {
		conversions_ = now;
		emit conversionsChanged();
	}
}

void StudioController::startReplay()
{
	if (!replayBuffer_)
		return;
	const bool vertical = recSettings_["picture"] == "vertical"; // with both, the horizontal one
	if (vertical && !studio_->vertical())
		return report(Status{Error{"vertical_off", "The replays are vertical, like the recording, and the vertical format is off. Turn it on under the preview, or choose Horizontal in Settings, Output, Recording.", {}}});
	ReplayConfig c;
	const QString dir = recSettings_["directory"].toString();
	c.directory = std::filesystem::path(dir.toStdWString());
	c.filenameFormat = ("Replay " + recSettings_["filenameFormat"].toString() + (vertical ? " vertical" : "")).toStdString();
	c.canvas = vertical ? studio_->verticalCanvas() : nullptr;
	c.container = recSettings_["container"].toString().toStdString();
	c.videoEncoderId = recSettings_["videoEncoder"].toString().toStdString();
	c.audioEncoderId = recSettings_["audioEncoder"].toString().toStdString();
	c.videoBitrateKbps = recSettings_["videoBitrate"].toInt();
	c.audioBitrateKbps = recSettings_["audioBitrate"].toInt();
	c.sameAsStream = recordingStream(vertical);
	c.seconds = recSettings_["replaySeconds"].toInt();
	if (dir == QDir::toNativeSeparators(QStandardPaths::writableLocation(QStandardPaths::MoviesLocation) + "/GetUp"))
		QDir().mkpath(dir);
	report(replayBuffer_->start(c));
	replayTimer_.start();
	pollReplay();
}

void StudioController::saveReplay()
{
	if (!replayBuffer_)
		return;
	report(replayBuffer_->save());
	pollReplay();
}

void StudioController::stopReplay()
{
	if (!replayBuffer_)
		return;
	report(replayBuffer_->stop());
	pollReplay();
}

QVariantMap StudioController::recordingSettings() const
{
	QVariantMap m = recSettings_;
	const Destination *d = m["quality"] == "stream" ? recordedStream(m["picture"] == "vertical") : nullptr;
	m["replayMemoryMb"] = replayMemoryMb(m["replaySeconds"].toInt(), d ? d->profile.videoKbps : m["videoBitrate"].toInt(), d ? d->profile.audioKbps : m["audioBitrate"].toInt());
	return m;
}

// shortcut: one existence check per replay on the UI thread, move it to a worker when lists reach thousands or sit on slow network drives.
void StudioController::refreshClips()
{
	QVariantList now;
	for (const QVariant &v : clips_) {
		QVariantMap c = v.toMap();
		const QFileInfo f(c["path"].toString());
		c["name"] = f.fileName();
		c["missing"] = !f.isFile();
		now.append(c);
	}
	if (now != clips_) {
		clips_ = now;
		emit clipsChanged();
	}
}

bool StudioController::clipReady(const QString &path)
{
	refreshClips();
	const auto c = std::ranges::find_if(clips_, [&](const QVariant &v) { return v.toMap()["path"].toString() == path; });
	const bool listed = c != clips_.end(), ready = listed && !c->toMap()["missing"].toBool();
	if (!ready)
		report(Status{Error{"not_found", listed ? "That replay was moved or deleted." : "That replay is not in the list.", {}}});
	return ready;
}

void StudioController::showClip(const QString &path)
{
	if (!clipReady(path))
		return;
	PIDLIST_ABSOLUTE item = ILCreateFromPathW(reinterpret_cast<const wchar_t *>(path.utf16()));
	const HRESULT hr = item ? SHOpenFolderAndSelectItems(item, 0, nullptr, 0) : E_FAIL;
	ILFree(item);
	report(SUCCEEDED(hr) ? Status{} : Status{Error{"open_failed", "Windows could not open the folder of that replay.", {}}});
}

void StudioController::playClip(const QString &path)
{
	if (clipReady(path))
		report(QDesktopServices::openUrl(QUrl::fromLocalFile(path)) ? Status{} : Status{Error{"open_failed", "Windows could not open that replay. Choose a player for this kind of file in Windows, or convert it to MP4.", {}}});
}

void StudioController::convertClip(const QString &path)
{
	if (clipReady(path))
		convert({path.toStdWString()});
}

void StudioController::removeClip(const QString &path)
{
	if (clips_.removeIf([&](const QVariant &v) { return v.toMap()["path"].toString() == path; }) == 0)
		return;
	emit clipsChanged();
	report({});
	saveClips();
}

void StudioController::openRecordingFolder()
{
	const QString dir = recSettings_["directory"].toString();
	if (!QFileInfo(dir).isDir() || !QDesktopServices::openUrl(QUrl::fromLocalFile(dir)))
		return report(Status{Error{"not_found", "The recording folder does not exist yet. The default one is created by the first recording or replay.", {}}});
	report({});
}

Status StudioController::applyRecordingSetting(const QString &key, const QVariant &value)
{
	auto bad = [](const char *code, const char *msg) { return Status{Error{code, msg, {}}}; };
	auto knownEncoder = [&](const QVariantList &list, const QString &id) {
		for (const QVariant &e : list)
			if (e.toMap().value("id").toString() == id)
				return true;
		return false;
	};
	QVariant v = value;
	if (key == "container" && !findContainer(value.toString().toStdString()))
		return bad("config_invalid", "Unknown recording format.");
	if ((key == "videoEncoder" && !knownEncoder(videoEncoders_, value.toString())) ||
	    (key == "audioEncoder" && !knownEncoder(audioEncoders_, value.toString())))
		return bad("encoder_unsupported", "That encoder is not available on this computer.");
	if (key == "quality" && value != "own" && value != "stream")
		return bad("config_invalid", "Choose the quality of the stream or its own.");
	if (key == "picture" && value != "horizontal" && value != "vertical" && value != "both")
		return bad("config_invalid", "Choose the horizontal picture, the vertical one or both.");
	if (key == "tracks") {
		bool ok = false;
		v = value.toInt(&ok);
		if (!ok || v.toInt() < 1 || v.toInt() > 63)
			return bad("config_invalid", "Choose at least one of the six audio tracks.");
	} else if (key == "replaySeconds") {
		bool ok = false;
		v = value.toInt(&ok);
		if (!ok || v.toInt() < 1 || v.toInt() > 1200)
			return bad("config_invalid", "Enter the replay length as 1 to 1200 seconds.");
	} else if (key == "videoBitrate" || key == "audioBitrate") {
		bool ok = false;
		v = value.toInt(&ok);
		if (!ok)
			return bad("config_invalid", "Enter a whole number of kbps.");
	} else if (key == "directory") { // the folder dialog gives a file: URL
		const QUrl url(value.toString());
		v = url.isLocalFile() ? QDir::toNativeSeparators(url.toLocalFile()) : value.toString();
	} else if (key == "filenameFormat" || key == "container" || key == "videoEncoder" || key == "audioEncoder" || key == "quality" || key == "picture") {
		v = value.toString();
	} else {
		return bad("config_invalid", "Unknown recording setting.");
	}
	recSettings_[key] = v;
	return {};
}

void StudioController::setRecordingSetting(const QString &key, const QVariant &value)
{
	if (recording_.value("state").toString() != "idle" || replay_.value("state").toString() != "idle")
		return report(Status{Error{"recording_active", "Stop the recording and the replay buffer before changing its settings.", {}}});
	if (key == "picture" && (value == "vertical" || value == "both") && !studio_->vertical())
		if (setVertical(true); !studio_->vertical())
			return; // it said why
	const Status s = applyRecordingSetting(key, value);
	if (!s.ok())
		return report(s);
	report({});
	if (key == "quality" || key == "picture") {
		publishStreamPlan();
		emit streamChanged();
	}
	emit recordingChanged();
	markDirty();
}

void StudioController::undo() { if (studio_) finishCut(), showFormat(studio_->undoFormat()), report(studio_->undo()); }
void StudioController::redo() { if (studio_) finishCut(), showFormat(studio_->redoFormat()), report(studio_->redo()); } // it can delete a scene: not the one about to go on air

bool StudioController::findItem(const Id &id, ItemInfo &item, SourceInfo &source) const
{
	if (!studio_)
		return false;
	for (const ItemInfo &i : studio_->scene(shownScene()).items)
		if (i.id == id)
			for (const SourceInfo &src : studio_->sources())
				if (src.id == i.sourceId) {
					item = i;
					source = src;
					return true;
				}
	return false;
}

void StudioController::selectItem(const QString &itemId)
{
	selected_ = itemId.toStdString();
	refresh(); // drops the selection again if the id is not an item of the on-air scene
}

void StudioController::setGeometry(const QString &itemId, const QVariantMap &g)
{
	ItemInfo item;
	SourceInfo src;
	if (!findItem(itemId.toStdString(), item, src))
		return report(Status{Error{"not_found", "That source is no longer in the scene.", {}}});
	ItemTransform t = item.transform;
	auto num = [&](const char *key, double &out) {
		bool ok = false;
		const double v = g.value(key).toDouble(&ok);
		if (g.contains(key) && ok && std::isfinite(v)) {
			out = v;
			return true;
		}
		return false;
	};
	double v = 0;
	if (num("x", v)) t.posX = float(v);
	if (num("y", v)) t.posY = float(v);
	if (num("rotation", v)) t.rotation = float(std::fmod(v, 360.0));
	if (num("cropLeft", v)) t.cropLeft = std::max(0, int(std::lround(v)));
	if (num("cropTop", v)) t.cropTop = std::max(0, int(std::lround(v)));
	if (num("cropRight", v)) t.cropRight = std::max(0, int(std::lround(v)));
	if (num("cropBottom", v)) t.cropBottom = std::max(0, int(std::lround(v)));
	double w = 0, h = 0;
	const bool wantW = num("width", w), wantH = num("height", h);
	if (wantW || wantH) {
		const int cw = int(src.width) - t.cropLeft - t.cropRight, ch = int(src.height) - t.cropTop - t.cropBottom;
		if (src.width == 0 || src.height == 0)
			return report(Status{Error{"size_unknown", "The source has not produced a picture yet, so its size cannot be set.", {}}});
		if (cw <= 0 || ch <= 0)
			return report(Status{Error{"config_invalid", "Crop leaves nothing visible.", {}}});
		if (wantW && w <= 0)
			return report(Status{Error{"config_invalid", "Width must be greater than 0.", {}}});
		if (wantH && h <= 0)
			return report(Status{Error{"config_invalid", "Height must be greater than 0.", {}}});
		// A flipped item has a negative scale: keep its sign, the user edits the magnitude.
		if (wantW) t.scaleX = float(t.scaleX < 0 ? -w / cw : w / cw);
		if (wantH) t.scaleY = float(t.scaleY < 0 ? -h / ch : h / ch);
	}
	report(studio_->setTransform(item.id, t));
}

void StudioController::renameSource(const QString &itemId, const QString &name)
{
	ItemInfo item;
	SourceInfo src;
	if (!findItem(itemId.toStdString(), item, src))
		return report(Status{Error{"not_found", "That source is no longer in the scene.", {}}});
	report(studio_->renameSource(item.sourceId, name.trimmed().toStdString()));
}

// Property list of any source id the studio knows (a source, a filter or the transition).
QVariantList StudioController::propertyList(obs_source_t *source)
{
	QVariantList out;
	auto props = describeProperties(source);
	if (!props) {
		message_ = QString::fromStdString(props.error.message);
		emit stateChanged();
		return out;
	}
	for (const PropertyDesc &p : *props.value) {
		QVariantList choices;
		for (const Choice &c : p.choices)
			choices.append(QVariantMap{{"label", QString::fromStdString(c.label)},
						   {"value", QString::fromStdString(c.value)},
						   {"disabled", c.disabled},
						   {"placeholder", c.placeholder}});
		out.append(QVariantMap{{"name", QString::fromStdString(p.name)},
				       {"label", QString::fromStdString(p.label)},
				       {"description", QString::fromStdString(p.description)},
				       {"type", typeName(p.type)},
				       {"visible", p.visible},
				       {"enabled", p.enabled},
				       {"min", p.min},
				       {"max", p.max},
				       {"step", p.step},
				       {"value", QString::fromStdString(p.value)},
				       {"editableList", p.editableList},
				       {"alpha", p.alpha},
				       {"choices", choices}});
	}
	return out;
}

QVariantList StudioController::properties(const QString &itemId)
{
	ItemInfo item;
	SourceInfo src;
	return findItem(itemId.toStdString(), item, src) ? propertyList(studio_->sourcePtr(item.sourceId)) : QVariantList{};
}

QString StudioController::audioKeyOf(const QString &ownerId) const { return ownerId.startsWith("audio:") ? ownerId.mid(6) : QString(); }

bool StudioController::mixerFilter(const QString &filterId) const { return mixer_ && mixer_->filterPtr(filterId.toStdString()); }

QVariantList StudioController::filterProperties(const QString &filterId)
{
	if (mixerFilter(filterId))
		return propertyList(mixer_->filterPtr(filterId.toStdString()));
	return studio_ ? propertyList(studio_->sourcePtr(filterId.toStdString())) : QVariantList{};
}

void StudioController::setFilterProperty(const QString &filterId, const QString &name, const QString &value)
{
	if (mixerFilter(filterId))
		reportAudio(getup::obs::setProperty(mixer_->filterPtr(filterId.toStdString()), name.toStdString(), value.toStdString()));
	else if (studio_)
		report(getup::obs::setProperty(*studio_, filterId.toStdString(), name.toStdString(), value.toStdString()));
}

QVariantList StudioController::filters(const QString &ownerId)
{
	std::vector<getup::obs::FilterInfo> list;
	ItemInfo item;
	SourceInfo src;
	if (const QString key = audioKeyOf(ownerId); !key.isEmpty()) {
		if (mixer_)
			list = mixer_->filters(key.toStdString());
	} else if (studio_ && findItem(ownerId.toStdString(), item, src)) {
		list = studio_->filters(item.sourceId);
	}
	QVariantList out;
	for (const getup::obs::FilterInfo &f : list)
		out.append(QVariantMap{{"id", QString::fromStdString(f.id)}, {"name", QString::fromStdString(f.name)}, {"typeId", QString::fromStdString(f.typeId)},
				       {"enabled", f.enabled}, {"audio", f.audio}});
	return out;
}

QVariantList StudioController::filterTypes(const QString &ownerId)
{
	std::vector<getup::obs::FilterType> types;
	ItemInfo item;
	SourceInfo src;
	if (!audioKeyOf(ownerId).isEmpty()) {
		if (mixer_)
			types = mixer_->filterTypes();
	} else if (studio_ && findItem(ownerId.toStdString(), item, src)) {
		types = studio_->filterTypes(item.sourceId);
	}
	QVariantList out;
	for (const getup::obs::FilterType &t : types)
		out.append(QVariantMap{{"id", QString::fromStdString(t.id)}, {"name", QString::fromStdString(t.name)}, {"audio", t.audio}});
	return out;
}

void StudioController::addFilter(const QString &ownerId, const QString &typeId, const QString &name)
{
	if (const QString key = audioKeyOf(ownerId); !key.isEmpty()) {
		if (!mixer_)
			return;
		auto r = mixer_->addFilter(key.toStdString(), typeId.toStdString(), name.trimmed().toStdString());
		return reportAudio(r ? Status{} : Status{r.error});
	}
	ItemInfo item;
	SourceInfo src;
	if (!studio_ || !findItem(ownerId.toStdString(), item, src))
		return report(Status{Error{"not_found", "That source is no longer in the scene.", {}}});
	auto r = studio_->addFilter(item.sourceId, typeId.toStdString(), name.trimmed().toStdString());
	report(r ? Status{} : Status{r.error});
}

void StudioController::removeFilter(const QString &filterId)
{
	if (mixerFilter(filterId))
		reportAudio(mixer_->removeFilter(filterId.toStdString()));
	else if (studio_)
		report(studio_->removeFilter(filterId.toStdString()));
}

void StudioController::moveFilter(const QString &filterId, int direction)
{
	const Move move = direction < 0 ? Move::Up : Move::Down;
	if (mixerFilter(filterId))
		reportAudio(mixer_->moveFilter(filterId.toStdString(), move));
	else if (studio_)
		report(studio_->moveFilter(filterId.toStdString(), move));
}

void StudioController::setFilterEnabled(const QString &filterId, bool on)
{
	if (mixerFilter(filterId))
		reportAudio(mixer_->setFilterEnabled(filterId.toStdString(), on));
	else if (studio_)
		report(studio_->setFilterEnabled(filterId.toStdString(), on));
}

void StudioController::renameFilter(const QString &filterId, const QString &name)
{
	if (mixerFilter(filterId))
		reportAudio(mixer_->renameFilter(filterId.toStdString(), name.trimmed().toStdString()));
	else if (studio_)
		report(studio_->renameFilter(filterId.toStdString(), name.trimmed().toStdString()));
}

void StudioController::resetFilter(const QString &filterId)
{
	if (mixerFilter(filterId))
		reportAudio(mixer_->resetFilter(filterId.toStdString()));
	else if (studio_)
		report(studio_->resetFilter(filterId.toStdString()));
}

QVariantList StudioController::monitorDevices()
{
	QVariantList out;
	bool listed = false;
	if (mixer_)
		for (const AudioDevice &d : mixer_->monitorDevices()) {
			out.append(QVariantMap{{"label", QString::fromStdString(d.label)}, {"value", QString::fromStdString(d.value)}});
			listed |= monitorId_ == QString::fromStdString(d.value);
		}
	if (!listed) // the saved choice stays visible, never silently replaced
		out.append(QVariantMap{{"label", "Saved device (not connected)"}, {"value", monitorId_}});
	return out;
}

void StudioController::setMonitorDevice(const QString &id)
{
	if (!mixer_)
		return;
	QString name;
	for (const QVariant &d : monitorDevices())
		if (d.toMap()["value"].toString() == id && d.toMap()["label"].toString() != "Saved device (not connected)")
			name = d.toMap()["label"].toString();
	if (name.isEmpty())
		return report(Status{Error{"config_invalid", "That monitoring device is not available.", {}}});
	const Status s = mixer_->setMonitorDevice(id.toStdString(), name.toStdString());
	if (s.ok()) {
		monitorId_ = id;
		monitorName_ = name;
		if (persistReady_ && !shutDown_)
			saveAppDoc();
		emit audioChanged();
	}
	report(s);
}

void StudioController::applyTrackPreset(const QString &preset)
{
	const bool isolated = preset == "isolated";
	if (!mixer_ || (!isolated && preset != "mix"))
		return report(Status{Error{"config_invalid", "Unknown track preset.", {}}});
	// Check everything first: a half-applied preset would be worse than none.
	if (recording_.value("state").toString() != "idle" || replay_.value("state").toString() != "idle")
		return report(Status{Error{"busy", "Stop the recording and the replay buffer before changing tracks.", {}}});
	if (isolated)
		for (const QVariant &c : containers())
			if (c.toMap()["key"] == recSettings_["container"] && !c.toMap()["multiTrack"].toBool())
				return report(Status{Error{"config_invalid", "This recording format carries one audio track. Choose another format first.", {}}});
	int bit = 2, used = 1;
	for (const StripInfo &i : mixer_->strips()) {
		mixer_->setTracks(i.key, isolated ? 1 | bit : 1);
		used |= isolated ? bit : 0;
		bit <<= 1;
	}
	setRecordingSetting("tracks", used);
	reportAudio({});
}

void StudioController::setSourceProperty(const QString &itemId, const QString &name, const QString &value)
{
	ItemInfo item;
	SourceInfo src;
	if (!findItem(itemId.toStdString(), item, src))
		return report(Status{Error{"not_found", "That source is no longer in the scene.", {}}});
	report(getup::obs::setProperty(*studio_, item.sourceId, name.toStdString(), value.toStdString()));
	static const QRegularExpression withPassword("://[^/\\s@]*:[^/\\s]*@|[?&]passphrase="); // the address of a network camera, or of SRT; it stays in the scene, where the source reads it
	if (value.contains(withPassword) && message_.isEmpty()) {
		message_ = "This address has a password in it. It is saved with the scene in a file that can be read, so do not share that file.";
		emit stateChanged();
	}
	// libobs applies a video source's update on its next video tick: refresh once more so the inspector's
	// pixel size reflects the new source size.
	QTimer::singleShot(100, this, &StudioController::refresh);
}

namespace {
// Upstream property that holds the stable target id of each capture class.
const char *targetProperty(const std::string &key)
{
	if (key == "display") return "monitor_id";
	if (key == "window" || key == "game") return "window"; // game_capture lists the same kind of target
	if (key == "video_device") return "video_device_id";
	return nullptr;
}
} // namespace

QVariantList StudioController::targets(const QString &kindKey)
{
	QVariantList out;
	const char *prop = targetProperty(kindKey.toStdString());
	const auto kinds = getup::obs::sourceKinds();
	const SourceKind *k = findKind(kinds, kindKey.toStdString());
	if (!studio_ || !prop || !k || !k->available)
		return out;
	// A throwaway instance only to ask the module for its list; it is not on air, so it captures nothing.
	auto probe = studio_->createSource(k->upstreamId, "target list", {});
	if (!probe)
		return out;
	if (auto list = listChoices(*studio_, *probe.value, prop))
		for (const Choice &c : realChoices(*list.value)) {
			const QString label = QString::fromStdString(c.label);
			out.append(QVariantMap{{"label", label.startsWith(": ") ? "Screen" + label.mid(1) : label}, {"value", QString::fromStdString(c.value)}}); // the panel of a laptop has no name
		}
	studio_->deleteSource(*probe.value);
	return out;
}

void StudioController::finishSetup(const QVariantList &captures)
{
	if (setupPending_) {
		setupPending_ = false;
		appDirty_ = true;
		markDirty();
		message_ = "You can run the setup again from Settings > Appearance.";
		emit stateChanged();
	}
	if (!items_.isEmpty()) // never over what is on air
		return;
	editVertical(false);
	QStringList problems;
	for (const QVariant &v : captures) {
		const QVariantMap c = v.toMap();
		const qsizetype before = items_.size();
		addCapture(c["kind"].toString(), c["value"].toString(), c["label"].toString());
		if (items_.size() > before)
			toPlace_.append({items_.last().toMap()["id"].toString(), c["corner"].toBool()});
		else
			problems << message_; // the next one would take its place
	}
	if (!problems.isEmpty()) {
		message_ = problems.join(" ");
		emit stateChanged();
	}
	placeTimer_.callOnTimeout(this, &StudioController::placeCaptures, Qt::UniqueConnection);
	placeUntil_.setRemainingTime(20000); // a camera can take seconds; one that never answers stays where it is
	placeTimer_.start(100);
}

void StudioController::placeCaptures()
{
	const double w = videoSettings_["width"].toInt(), h = videoSettings_["height"].toInt();
	toPlace_.removeIf([&](const std::pair<QString, bool> &p) {
		ItemInfo item;
		SourceInfo src;
		if (!findItem(p.first.toStdString(), item, src))
			return true; // removed meanwhile, or another scene is being edited
		if (src.width == 0 || src.height == 0)
			return false;
		const double wide = w / 4, tall = wide * src.height / src.width, margin = h / 36;
		p.second ? setGeometry(p.first, {{"x", w - wide - margin}, {"y", h - tall - margin}, {"width", wide}, {"height", tall}}) : arrange(p.first, "fit");
		return true;
	});
	if (toPlace_.isEmpty() || placeUntil_.hasExpired()) {
		toPlace_.clear();
		placeTimer_.stop();
	}
}

void StudioController::addCapture(const QString &kindKey, const QString &value, const QString &label)
{
	if (!studio_)
		return;
	const std::string key = kindKey.toStdString();
	const char *prop = targetProperty(key);
	const auto kinds = getup::obs::sourceKinds();
	const SourceKind *k = findKind(kinds, key);
	if (!prop || !k || !k->available || value.isEmpty())
		return report(Status{Error{"source_unsupported", "This capture class or target is not available.", {}}});
	DataRef d(obs_data_create());
	obs_data_set_string(d.get(), prop, value.toUtf8().constData());
	if (key == "game") { // hook this one game (by executable), not "any fullscreen game"
		obs_data_set_string(d.get(), "capture_mode", "window");
		obs_data_set_int(d.get(), "priority", 1);
	}
	auto src = studio_->createSource(k->upstreamId, label.toStdString().empty() ? k->label : label.toStdString(), obs_data_get_json(d.get()));
	if (!src)
		return report(Status{src.error});
	auto item = studio_->addItem(editScene(), *src.value);
	if (!item) {
		studio_->deleteSource(*src.value);
		return report(Status{item.error});
	}
	report({});
}
