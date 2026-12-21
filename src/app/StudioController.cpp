#include "StudioController.h"

#include "PreviewHost.h"
#include "SourceCatalog.h"

#include <QCoreApplication>
#include <QDir>
#include <QStandardPaths>
#include <algorithm>
#include <cmath>

using namespace getup::obs;

namespace {
// Size shown to the user is what is drawn: (source size - crop) * scale. Without a first frame the source
// size is 0, so the size is unknown and cannot be edited (position, rotation and crop still can).
QVariantMap selectionMap(const ItemInfo &i, const SourceInfo &s)
{
	const ItemTransform &t = i.transform;
	const bool known = s.width > 0 && s.height > 0;
	return {{"id", QString::fromStdString(i.id)},
		{"name", QString::fromStdString(i.sourceName)},
		{"locked", i.locked},
		{"sizeKnown", known},
		{"sourceWidth", int(s.width)},
		{"sourceHeight", int(s.height)},
		{"x", double(t.posX)},
		{"y", double(t.posY)},
		{"width", known ? double(std::abs(t.scaleX)) * (int(s.width) - t.cropLeft - t.cropRight) : 0.0},
		{"height", known ? double(std::abs(t.scaleY)) * (int(s.height) - t.cropTop - t.cropBottom) : 0.0},
		{"rotation", double(t.rotation)},
		{"cropLeft", t.cropLeft},
		{"cropTop", t.cropTop},
		{"cropRight", t.cropRight},
		{"cropBottom", t.cropBottom}};
}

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
	default: return "unsupported";
	}
}
} // namespace

StudioController::~StudioController() { shutdown(); }

StudioController::StudioController(QObject *parent) : QObject(parent)
{
	saveTimer_.setSingleShot(true);
	saveTimer_.setInterval(1500); // debounce: a drag or a typed value is one save
	connect(&saveTimer_, &QTimer::timeout, this, &StudioController::saveNow);
	audioTimer_.setInterval(33);
	connect(&audioTimer_, &QTimer::timeout, this, &StudioController::pollAudio);
	recTimer_.setInterval(500);
	connect(&recTimer_, &QTimer::timeout, this, &StudioController::pollRecording);
	streamTimer_.setInterval(500);
	connect(&streamTimer_, &QTimer::timeout, this, &StudioController::pollStream);
	streaming_ = {{"state", "idle"}, {"seconds", 0.0}, {"bytes", 0}, {"kbps", 0.0}, {"frames", 0}, {"dropped", 0}, {"congestion", 0.0}, {"reconnects", 0}, {"error", ""}, {"host", ""}};
	recording_ = {{"state", "idle"}, {"seconds", 0.0}, {"bytes", 0}, {"frames", 0}, {"dropped", 0}, {"path", ""}, {"error", ""}};
}

bool StudioController::start()
{
	RuntimeConfig cfg;
	// <stage>/bin/64bit/GetUp.exe -> <stage>
	cfg.stageRoot = QDir(QCoreApplication::applicationDirPath()).absoluteFilePath("../..").toStdString();
	cfg.stageRoot = std::filesystem::weakly_canonical(cfg.stageRoot);
	auto rt = ObsRuntime::create(cfg);
	if (!rt) {
		engineError_ = QString::fromStdString(rt.error.message);
		if (rt.error.code == "graphics_unsupported")
			engineError_ += " Use a Direct3D 11 capable GPU, or switch the app to the other GPU in Windows graphics settings.";
		emit stateChanged();
		return false;
	}
	runtime_ = std::move(*rt.value);
	studio_ = std::make_unique<Studio>(*runtime_);
	recorder_ = std::make_unique<Recorder>(*runtime_);
	streamer_ = std::make_unique<Streamer>(*runtime_);
	for (const std::string &n : listStreamServices())
		streamServices_.append(QString::fromStdString(n));
	// OBS layout: desktop audio on output channel 1, mic/aux on 3. Desktop captures the default output from the
	// start (like OBS); the microphone stays off until the user picks a device, so nothing listens unasked.
	mixer_ = std::make_unique<AudioMixer>(*runtime_);
	Status audioStatus = mixer_->addStrip({"desktop", "Desktop Audio", "wasapi_output_capture", 1});
	if (audioStatus.ok())
		audioStatus = mixer_->addStrip({"mic", "Mic/Aux", "wasapi_input_capture", 3});
	if (audioStatus.ok())
		audioStatus = mixer_->setDevice("desktop", "default");
	audioError_ = QString::fromStdString(audioStatus.error.message);
	for (const StripInfo &i : mixer_->strips())
		audioKeys_.append(QString::fromStdString(i.key));
	emit audioKeysChanged();
	publishAudio();
	emit audioChanged(); // also carries audioError
	for (const EncoderOption &e : listEncoders(true))
		videoEncoders_.append(QVariantMap{{"id", QString::fromStdString(e.id)}, {"label", QString::fromStdString(e.label)}});
	for (const EncoderOption &e : listEncoders(false))
		audioEncoders_.append(QVariantMap{{"id", QString::fromStdString(e.id)}, {"label", QString::fromStdString(e.label)}});
	initPersistence(); // profile (recording/stream settings, saved key) and scene collection; a fresh install gets "Scene 1"
	refresh();
	emit streamChanged();
	emit recordingChanged(); // settings and encoder lists now exist; QML may have bound to them while empty
	return true;
}

void StudioController::attachPreview(PreviewHost *host)
{
	auto create = [this](quintptr hwnd, int w, int h) {
		if (!runtime_ || preview_)
			return;
		auto p = Preview::create(*runtime_, reinterpret_cast<void *>(hwnd), uint32_t(w), uint32_t(h));
		if (p) {
			preview_ = std::move(*p.value);
			message_.clear();
		} else {
			// A failed preview never stops the studio or an output (PLAN 3.3).
			message_ = QString::fromStdString("Preview unavailable: " + p.error.message);
		}
		emit stateChanged();
	};
	connect(host, &PreviewHost::surfaceReady, this, create);
	connect(host, &PreviewHost::surfaceResized, this, [this](int w, int h) {
		if (preview_)
			preview_->resize(uint32_t(w), uint32_t(h));
	});
	connect(host, &PreviewHost::surfaceVisibleChanged, this, [this](bool visible) {
		if (preview_)
			preview_->setEnabled(visible);
	});
	connect(host, &PreviewHost::surfaceAboutToBeDestroyed, this, [this] {
		preview_.reset();
		emit stateChanged();
	});
	// The window may have been shown before this subscriber (and the engine) existed: catch up.
	if (host->surfaceIsReady()) {
		create(host->nativeHandle(), host->physicalSize().width(), host->physicalSize().height());
		if (preview_)
			preview_->setEnabled(host->surfaceVisible());
	}
}

void StudioController::report(const Status &s)
{
	message_ = s.ok() ? QString() : QString::fromStdString(s.error.message);
	refresh();
}

void StudioController::refresh()
{
	markDirty(); // every studio edit ends here; selection-only refreshes cost one identical autosave
	scenes_.clear();
	items_.clear();
	kinds_.clear();
	selection_.clear();
	if (studio_) {
		const Id program = studio_->programScene();
		const std::vector<SourceInfo> sources = studio_->sources();
		for (const SceneInfo &s : studio_->scenes()) {
			scenes_.append(QVariantMap{{"id", QString::fromStdString(s.id)}, {"name", QString::fromStdString(s.name)}, {"program", s.id == program}});
			if (s.id != program)
				continue;
			for (const ItemInfo &i : s.items) {
				items_.append(QVariantMap{{"id", QString::fromStdString(i.id)},
							  {"name", QString::fromStdString(i.sourceName)},
							  {"visible", i.visible},
							  {"locked", i.locked}});
				if (i.id == selected_)
					for (const SourceInfo &src : sources)
						if (src.id == i.sourceId)
							selection_ = selectionMap(i, src);
			}
		}
		if (selection_.isEmpty())
			selected_.clear(); // the item was removed or the on-air scene changed
		for (const SourceKind &k : getup::obs::sourceKinds())
			kinds_.append(QVariantMap{{"key", QString::fromStdString(k.key)},
						  {"label", QString::fromStdString(k.label)},
						  {"available", k.available},
						  {"reason", QString::fromStdString(k.reason)}});
	}
	emit stateChanged();
}

void StudioController::addScene(const QString &name)
{
	if (!studio_)
		return;
	auto r = studio_->createScene(name.toStdString());
	if (!r)
		return report(Status{r.error});
	report(studio_->setProgramScene(*r.value));
}

void StudioController::selectScene(const QString &id) { if (studio_) report(studio_->setProgramScene(id.toStdString())); }

void StudioController::duplicateScene(const QString &id)
{
	if (!studio_)
		return;
	for (const SceneInfo &s : studio_->scenes())
		if (s.id == id.toStdString()) {
			auto r = studio_->duplicateScene(s.id, s.name + " copy");
			return r ? report(studio_->setProgramScene(*r.value)) : report(Status{r.error});
		}
}

void StudioController::deleteScene(const QString &id)
{
	if (!studio_)
		return;
	if (studio_->scenes().size() < 2) // the program channel always needs a scene
		return report(Status{Error{"last_scene", "The last scene cannot be deleted.", {}}});
	report(studio_->deleteScene(id.toStdString()));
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
	if (k->key == "color")
		settings = "{\"color\":4283782485,\"width\":" + std::to_string(runtime_->config().width) + ",\"height\":" + std::to_string(runtime_->config().height) + "}"; // 0xFF555555 ABGR; fills the canvas
	auto src = studio_->createSource(k->upstreamId, name.toStdString(), settings);
	if (!src)
		return report(Status{src.error});
	for (const SceneInfo &s : studio_->scenes())
		if (s.id == studio_->programScene()) {
			auto item = studio_->addItem(s.id, *src.value);
			return item ? report({}) : report(Status{item.error});
		}
}

void StudioController::removeItem(const QString &id) { if (studio_) report(studio_->removeItem(id.toStdString())); }
void StudioController::setVisible(const QString &id, bool v) { if (studio_) report(studio_->setVisible(id.toStdString(), v)); }
void StudioController::setLocked(const QString &id, bool v) { if (studio_) report(studio_->setLocked(id.toStdString(), v)); }
void StudioController::moveItem(const QString &id, int dir) { if (studio_) report(studio_->moveItem(id.toStdString(), dir > 0 ? Move::Up : Move::Down)); }
void StudioController::pollRecording()
{
	if (!recorder_)
		return;
	const RecorderInfo i = recorder_->info();
	static const char *names[] = {"idle", "starting", "recording", "stopping"};
	const QString was = recording_.value("state").toString();
	recording_ = {{"state", names[int(i.state)]},
		      {"seconds", i.seconds},
		      {"bytes", qulonglong(i.bytes)},
		      {"frames", i.frames},
		      {"dropped", i.droppedFrames},
		      {"path", QDir::toNativeSeparators(QString::fromStdString(i.path.string()))},
		      {"error", QString::fromStdString(i.lastError)}};
	if (i.state == RecorderState::Idle) {
		recTimer_.stop();
		if (was != "idle" && !i.lastError.empty()) { // the output died on its own: say so in the status line
			message_ = QString::fromStdString(i.lastError);
			emit stateChanged();
		}
	}
	emit recordingChanged();
}

void StudioController::pollStream()
{
	if (!streamer_)
		return;
	const StreamInfo i = streamer_->info();
	static const char *names[] = {"idle", "connecting", "live", "reconnecting", "stopping"};
	const QString was = streaming_.value("state").toString();
	streaming_ = {{"state", names[int(i.state)]},
		      {"seconds", i.seconds},
		      {"bytes", qulonglong(i.bytes)},
		      {"kbps", i.kbps},
		      {"frames", i.frames},
		      {"dropped", i.droppedFrames},
		      {"congestion", double(i.congestion)},
		      {"reconnects", i.reconnects},
		      {"error", QString::fromStdString(i.lastError)},
		      {"host", streaming_.value("host")}};
	if (i.state == StreamState::Idle) {
		streamTimer_.stop();
		if (was != "idle" && !i.lastError.empty()) { // the stream died on its own: say so in the status line
			message_ = QString::fromStdString(i.lastError);
			emit stateChanged();
		}
	}
	emit streamChanged();
}

// The key is never copied into streamSettings_: QML only learns whether one is set.
void StudioController::publishStreamSettings()
{
	streamServers_.clear();
	if (!streamService_.isEmpty())
		for (const ServerOption &o : listStreamServers(streamService_.toStdString()))
			streamServers_.append(QVariantMap{{"label", QString::fromStdString(o.label)}, {"value", QString::fromStdString(o.url)}});
	streamSettings_["service"] = streamService_;
	streamSettings_["server"] = streamServer_;
	streamSettings_["hasKey"] = !streamKey_.isEmpty();
	streamSettings_["warning"] = streamService_.isEmpty() ? QString::fromStdString(streamServerWarning(streamServer_.toStdString())) : QString();
}

void StudioController::startStreaming()
{
	if (!streamer_)
		return;
	StreamConfig c;
	c.service = streamService_.toStdString();
	c.server = streamServer_.trimmed().toStdString();
	c.key = streamKey_.toStdString();
	c.videoEncoderId = streamSettings_["videoEncoder"].toString().toStdString();
	c.audioEncoderId = streamSettings_["audioEncoder"].toString().toStdString();
	c.videoBitrateKbps = streamSettings_["videoBitrate"].toInt();
	c.audioBitrateKbps = streamSettings_["audioBitrate"].toInt();
	c.delaySec = streamSettings_["delay"].toInt();
	c.reconnectRetries = streamSettings_["retries"].toInt();
	report(streamer_->start(c));
	// Only the host is ever shown; the path and query of the address may carry credentials.
	streaming_["host"] = streamService_.isEmpty() ? QString::fromStdString(streamServerHost(c.server)) : streamService_;
	streamTimer_.start();
	pollStream();
}

void StudioController::stopStreaming()
{
	if (!streamer_)
		return;
	report(streamer_->stop());
	pollStream();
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
		const Error e = runtime_->resetVideo(uint32_t(w), uint32_t(h), f->num, f->den);
		if (!e.code.empty())
			return Status{e};
	}
	videoSettings_ = {{"width", w}, {"height", h}, {"fps", next["fps"].toString()}};
	return {};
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
	if (key == "service") {
		const QString v = value.toString();
		if (!v.isEmpty() && !streamServices_.contains(v))
			return bad("service_unknown", "That streaming service is not in the list.");
		if (v == streamService_)
			return {};
		if (streamService_.isEmpty())
			customServer_ = streamServer_; // the custom address is kept while a preset is chosen
		streamService_ = v;
		streamServer_.clear();
		publishStreamSettings(); // fills streamServers_ for the new preset
		streamServer_ = v.isEmpty() ? customServer_ : (streamServers_.isEmpty() ? QString() : streamServers_.first().toMap().value("value").toString());
	} else if (key == "server") {
		streamServer_ = value.toString().trimmed();
	} else if (key == "key") {
		streamKey_ = value.toString().trimmed(); // "" clears it
	} else if (key == "videoEncoder" || key == "audioEncoder") {
		if (!knownEncoder(key == "videoEncoder" ? videoEncoders_ : audioEncoders_, value.toString()))
			return bad("encoder_unsupported", "That encoder is not available on this computer.");
		streamSettings_[key] = value.toString();
	} else if (key == "videoBitrate") {
		if (!number(100, 100000, n)) return range(100, 100000, "Video bitrate");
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

void StudioController::setStreamSetting(const QString &key, const QVariant &value)
{
	if (streaming_.value("state").toString() != "idle")
		return report(Status{Error{"streaming_active", "Stop the stream before changing its settings.", {}}});
	const Status s = applyStreamSetting(key, value);
	if (!s.ok())
		return report(s);
	if (key == "key")
		storeStreamKey(); // straight to the vault, not debounced: a key must not be lost to a crash
	report({});
	emit streamChanged();
	markDirty();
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
									  {"volumeDb", double(i.volumeDb)}};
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
	if (++audioTicks_ % 60 == 0) { // ~2 s: unplugging or plugging a device changes the state shown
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

void StudioController::restartAudio(const QString &key)
{
	if (!mixer_)
		return;
	reportAudio(mixer_->restart(key.toStdString()));
}

void StudioController::startRecording()
{
	if (!recorder_)
		return;
	RecorderConfig c;
	const QString dir = recSettings_["directory"].toString();
	c.directory = std::filesystem::path(dir.toStdWString());
	c.filenameFormat = recSettings_["filenameFormat"].toString().toStdString();
	c.container = recSettings_["container"].toString().toStdString();
	c.videoEncoderId = recSettings_["videoEncoder"].toString().toStdString();
	c.audioEncoderId = recSettings_["audioEncoder"].toString().toStdString();
	c.videoBitrateKbps = recSettings_["videoBitrate"].toInt();
	c.audioBitrateKbps = recSettings_["audioBitrate"].toInt();
	// Only the default folder is created on demand; a mistyped custom folder must be reported, not created.
	if (dir == QDir::toNativeSeparators(QStandardPaths::writableLocation(QStandardPaths::MoviesLocation) + "/GetUp"))
		QDir().mkpath(dir);
	report(recorder_->start(c));
	recTimer_.start();
	pollRecording();
}

void StudioController::stopRecording()
{
	if (!recorder_)
		return;
	report(recorder_->stop());
	pollRecording();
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
	if (key == "container" && value.toString() != "mkv" && value.toString() != "mp4" && value.toString() != "mov")
		return bad("config_invalid", "The container must be mkv, mp4 or mov.");
	if ((key == "videoEncoder" && !knownEncoder(videoEncoders_, value.toString())) ||
	    (key == "audioEncoder" && !knownEncoder(audioEncoders_, value.toString())))
		return bad("encoder_unsupported", "That encoder is not available on this computer.");
	if (key == "videoBitrate" || key == "audioBitrate") {
		bool ok = false;
		v = value.toInt(&ok);
		if (!ok)
			return bad("config_invalid", "Enter a whole number of kbps.");
	} else if (key == "directory" || key == "filenameFormat" || key == "container" || key == "videoEncoder" || key == "audioEncoder") {
		v = value.toString();
	} else {
		return bad("config_invalid", "Unknown recording setting.");
	}
	recSettings_[key] = v;
	return {};
}

void StudioController::setRecordingSetting(const QString &key, const QVariant &value)
{
	if (recording_.value("state").toString() != "idle")
		return report(Status{Error{"recording_active", "Stop the recording before changing its settings.", {}}});
	const Status s = applyRecordingSetting(key, value);
	if (!s.ok())
		return report(s);
	report({});
	emit recordingChanged();
	markDirty();
}

void StudioController::undo() { if (studio_) report(studio_->undo()); }
void StudioController::redo() { if (studio_) report(studio_->redo()); }

bool StudioController::findItem(const Id &id, ItemInfo &item, SourceInfo &source) const
{
	if (!studio_)
		return false;
	for (const SceneInfo &s : studio_->scenes()) {
		if (s.id != studio_->programScene())
			continue;
		for (const ItemInfo &i : s.items)
			if (i.id == id)
				for (const SourceInfo &src : studio_->sources())
					if (src.id == i.sourceId) {
						item = i;
						source = src;
						return true;
					}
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

QVariantList StudioController::properties(const QString &itemId)
{
	QVariantList out;
	ItemInfo item;
	SourceInfo src;
	if (!findItem(itemId.toStdString(), item, src))
		return out;
	auto props = describeProperties(*studio_, item.sourceId);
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
				       {"choices", choices}});
	}
	return out;
}

void StudioController::setSourceProperty(const QString &itemId, const QString &name, const QString &value)
{
	ItemInfo item;
	SourceInfo src;
	if (!findItem(itemId.toStdString(), item, src))
		return report(Status{Error{"not_found", "That source is no longer in the scene.", {}}});
	report(getup::obs::setProperty(*studio_, item.sourceId, name.toStdString(), value.toStdString()));
	// libobs applies a video source's update on its next video tick: refresh once more so the inspector's
	// pixel size reflects the new source size.
	QTimer::singleShot(100, this, &StudioController::refresh);
}

namespace {
// Upstream property that holds the stable target id of each capture class.
const char *targetProperty(const std::string &key)
{
	if (key == "display") return "monitor_id";
	if (key == "window") return "window";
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
		for (const Choice &c : realChoices(*list.value))
			out.append(QVariantMap{{"label", QString::fromStdString(c.label)}, {"value", QString::fromStdString(c.value)}});
	studio_->deleteSource(*probe.value);
	return out;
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
	auto src = studio_->createSource(k->upstreamId, label.toStdString().empty() ? k->label : label.toStdString(), obs_data_get_json(d.get()));
	if (!src)
		return report(Status{src.error});
	auto item = studio_->addItem(studio_->programScene(), *src.value);
	if (!item) {
		studio_->deleteSource(*src.value);
		return report(Status{item.error});
	}
	report({});
}
