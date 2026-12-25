// Saved setup of StudioController: profile (settings) and scene collection documents, the stream-key vault, autosave and
// the clean-exit marker. Documents never contain the key; see storage/Storage.h for the file guarantees.
#include <QJsonArray>
#include "Platforms.h"
#include "StudioController.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QFile>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QScreen>
#include <QStandardPaths>
#include <QUrl>
#include <QUuid>

using namespace getup::obs;
using getup::storage::LoadResult;

namespace {
const char *const kRecordingKeys[] = {"picture", "quality", "directory", "filenameFormat", "container", "videoEncoder", "audioEncoder", "videoBitrate", "audioBitrate", "tracks", "replaySeconds"};
const char *const kStreamNumberKeys[] = {"videoEncoder", "audioEncoder", "videoBitrate", "audioBitrate", "delay", "retries", "uploadMbps"};

const char *const kFirstDestination = "main"; // of a new profile, and of one saved when there was only one: its secrets are under the profile alone
QString refOf(const char *what, const QString &profileId, const QString &destinationId) { return what + profileId + (destinationId == kFirstDestination ? QString() : "-" + destinationId); }
QString keyRef(const QString &profileId, const QString &destinationId) { return refOf("stream-", profileId, destinationId); }
QString serverRef(const QString &profileId, const QString &destinationId) { return refOf("server-", profileId, destinationId); } // only an address with "?": a token can follow it

QString localPath(const QString &p) { return p.startsWith("file:") ? QUrl(p).toLocalFile() : p; }

QString summarize(const QStringList &parts, int maxParts = 4)
{
	QStringList shown = parts.mid(0, maxParts);
	if (parts.size() > maxParts)
		shown << QString("(%1 more)").arg(parts.size() - maxParts);
	return shown.join(" ");
}
} // namespace

void StudioController::markDirty()
{
	if (!persistReady_ || loading_ || shutDown_)
		return;
	saveTimer_.start();
	setSaving("pending", saving_["error"].toString());
}

void StudioController::setSaving(const QString &state, const QString &error)
{
	const QVariantMap next{{"state", state}, {"error", error}};
	if (next == saving_)
		return;
	saving_ = next;
	emit savingChanged();
}

void StudioController::resetProfileDefaults()
{
	recSettings_ = {{"picture", "horizontal"},
			{"quality", "own"},
			{"directory", QDir::toNativeSeparators(QStandardPaths::writableLocation(QStandardPaths::MoviesLocation) + "/GetUp")},
			{"filenameFormat", "%CCYY-%MM-%DD %hh-%mm-%ss"},
			{"container", "mkv"},
			{"videoEncoder", "obs_x264"},
			{"audioEncoder", "ffmpeg_aac"},
			{"videoBitrate", 6000},
			{"audioBitrate", 160},
			{"tracks", 1},
			{"replaySeconds", 30}};
	streamSettings_ = {{"videoEncoder", "obs_x264"}, {"audioEncoder", "ffmpeg_aac"}, {"videoBitrate", 6000}, {"audioBitrate", 160}, {"delay", 0}, {"retries", 20}, {"uploadMbps", 0}};
	applyVideo({{"width", 1920}, {"height", 1080}, {"fps", "60"}}); // outputs are idle whenever a profile loads
	destinations_.clear();
	starting_.clear();
	selectedDestination_ = 0;
	newDestination(kFirstDestination);
	streaming_ = idleStream();
	publishStreamSettings();
}

// ---- documents ------------------------------------------------------------------------------

QJsonObject StudioController::profileDoc() const
{
	QJsonObject rec, stream;
	for (const char *k : kRecordingKeys)
		rec[k] = QJsonValue::fromVariant(recSettings_.value(k));
	for (const char *k : kStreamNumberKeys)
		stream[k] = QJsonValue::fromVariant(streamSettings_.value(k));
	QJsonArray destinations;
	for (const Destination &d : destinations_)
		destinations.append(QJsonObject{{"id", d.id}, {"name", d.name}, {"enabled", d.enabled}, {"ownBitrate", d.ownKbps}, {"service", d.service}, {"test", d.test}, {"vertical", d.vertical},
						{"server", getup::typedServer(d.service.toStdString()) ? d.server.section('?', 0, 0) : d.server},
						{"customServer", (d.service.isEmpty() ? d.server : d.customServer).section('?', 0, 0)}});
	stream["destinations"] = destinations;
	const QJsonObject video{{"width", videoSettings_["width"].toInt()}, {"height", videoSettings_["height"].toInt()}, {"fps", videoSettings_["fps"].toString()}};
	return {{"recording", rec}, {"stream", stream}, {"video", video}}; // no key and no "?..." of the address: they live in the vault
}

QJsonObject StudioController::collectionDoc() const
{
	QJsonObject audio;
	if (mixer_)
		for (const StripInfo &i : mixer_->strips())
			audio[QString::fromStdString(i.key)] = QJsonObject{{"deviceId", QString::fromStdString(i.deviceId)}, {"muted", i.muted}, {"volumeDb", double(i.volumeDb)}, {"tracks", i.tracks},
								    {"balance", double(i.balance)}, {"syncMs", i.syncMs}, {"monitor", kMonitorNames[int(i.monitor)]},
								    {"filters", QJsonDocument::fromJson(QByteArray::fromStdString(mixer_->exportFilters(i.key))).object().value("filters")}};
	const QJsonDocument studio = QJsonDocument::fromJson(QByteArray::fromStdString(studio_->exportJson()));
	return {{"studio", studio.object()}, {"audio", audio}};
}

void StudioController::applyProfile(const QString &id, QStringList &notes)
{
	resetProfileDefaults();
	if (id.isEmpty())
		return;
	const LoadResult r = profilesLib_->load(id);
	if (!r.note.isEmpty())
		notes << r.note;
	if (r.ok) {
		const QJsonObject rec = r.doc.value("recording").toObject(), st = r.doc.value("stream").toObject();
		QStringList bad;
		for (const char *k : kRecordingKeys)
			if (rec.contains(k) && !applyRecordingSetting(k, rec.value(k).toVariant()).ok())
				bad << k;
		for (const char *k : kStreamNumberKeys)
			if (st.contains(k) && !applyStreamSetting(k, st.value(k).toVariant()).ok())
				bad << k;
		const QJsonObject vid = r.doc.value("video").toObject();
		if (!vid.isEmpty() && !applyVideo(vid.toVariantMap()).ok())
			bad << "video";
		QJsonArray saved = st.value("destinations").toArray();
		if (saved.isEmpty()) // from before there could be more than one
			saved.append(st);
		destinations_.clear();
		for (const QJsonValue &v : saved) {
			const QJsonObject o = v.toObject();
			static const QRegularExpression good("^[A-Za-z0-9]{1,16}$");
			QString own = o.value("id").toString(saved.size() == 1 ? kFirstDestination : "");
			if (!good.match(own).hasMatch() || findDestination(own))
				own = QUuid::createUuid().toString(QUuid::Id128).left(12);
			Destination &d = newDestination(own);
			selectedDestination_ = destinations_.size() - 1; // applyStreamSetting works on the selected one
			d.name = o.value("name").toString().simplified().left(40);
			d.enabled = o.value("enabled").toBool(true);
			d.vertical = o.value("vertical").toBool();
			if (!applyStreamSetting("ownBitrate", o.value("ownBitrate").toVariant().toInt()).ok())
				bad << "ownBitrate";
			d.customServer = o.value("customServer").toString();
			if (const auto whole = vault_->load(serverRef(id, own)))
				d.customServer = QString::fromUtf8(*whole);
			else if (d.customServer.contains('?')) // saved by a version that kept it in the document; the next save removes it there
				vault_->store(serverRef(id, own), d.customServer.toUtf8());
			d.server = d.customServer;
			if (!o.value("service").toString().isEmpty()) {
				if (applyStreamSetting("service", o.value("service").toString()).ok()) { // picks the first server of the preset
					const QString server = o.value("server").toString();
					if (d.service == getup::kTikTok) { // its address is typed, and with a "?" it takes the place of the custom one in the vault
						const auto whole = vault_->load(serverRef(id, own));
						const bool its = whole && !server.isEmpty() && QString::fromUtf8(*whole).section('?', 0, 0) == server;
						d.server = its ? QString::fromUtf8(*whole) : server;
						if (its)
							d.customServer = o.value("customServer").toString();
					}
					if (o.value("test").toBool())
						(void)applyStreamSetting("test", true); // refused for a service without it
					for (const QVariant &s : streamServers_)
						if (s.toMap().value("value").toString() == server)
							d.server = server;
				} else {
					bad << "service";
				}
			}
		}
		selectedDestination_ = 0;
		if (!bad.isEmpty())
			notes << QString("Some saved settings were not valid on this computer and were reset: %1.").arg(bad.join(", "));
	}
	QString why;
	for (Destination &d : destinations_)
		if (const auto key = vault_->load(keyRef(id, d.id), &why))
			d.key = QString::fromUtf8(*key);
	if (!why.isEmpty())
		notes << why;
	publishStreamSettings();
}

bool StudioController::applyCollection(const QString &id, QStringList &notes)
{
	std::vector<std::string> warnings;
	bool ok = false;
	QString original;
	QJsonObject audio;
	if (!id.isEmpty()) {
		const LoadResult r = collectionsLib_->load(id);
		if (!r.note.isEmpty())
			notes << r.note;
		if (r.ok) {
			audio = r.doc.value("audio").toObject();
			const QByteArray studioJson = QJsonDocument(r.doc.value("studio").toObject()).toJson(QJsonDocument::Compact);
			const Status s = studio_->importJson(studioJson.toStdString(), warnings);
			ok = s.ok();
			if (!ok)
				notes << "The scene collection could not be loaded: " + QString::fromStdString(s.error.message);
		}
	}
	if (!ok)
		studio_->importJson("{}", warnings);
	for (const std::string &w : warnings)
		notes << QString::fromStdString(w) + ".";
	if (!warnings.empty() || !ok) { // something was left out or unreadable: the next autosave must not be the only copy
		const QString src = QDir(dataDir_).filePath("config/collections/" + id + ".json"), dst = QDir(dataDir_).filePath("config/backups");
		QDir().mkpath(dst);
		if (QFile::exists(src))
			QFile::copy(src, dst + "/" + id + "-" + QDateTime::currentDateTime().toString("yyyyMMdd-hhmmss") + ".json");
	}
	if (studio_->scenes().empty()) {
		auto first = studio_->createScene("Scene 1");
		if (first)
			studio_->setProgramScene(*first.value);
	}
	if (mixer_) {
		for (const StripInfo &i : mixer_->strips()) {
			const QString key = QString::fromStdString(i.key);
			const QJsonObject o = audio.value(key).toObject();
			mixer_->setVolumeDb(i.key, o.value("volumeDb").toDouble(0));
			mixer_->setMuted(i.key, o.value("muted").toBool(false));
			mixer_->setTracks(i.key, o.value("tracks").toInt(1));
			// Set every one, so nothing carries over from the previous collection; a bad saved value leaves the default.
			mixer_->setBalance(i.key, 0);
			mixer_->setBalance(i.key, float(o.value("balance").toDouble(0)));
			mixer_->setSyncMs(i.key, 0);
			mixer_->setSyncMs(i.key, o.value("syncMs").toInt(0));
			const QString monitor = o.value("monitor").toString("off");
			mixer_->setMonitor(i.key, monitor == kMonitorNames[1] ? Monitor::Only : monitor == kMonitorNames[2] ? Monitor::Both : Monitor::Off);
			const QJsonObject filters{{"filters", o.value("filters").toArray()}};
			if (const Status f = mixer_->importFilters(i.key, QJsonDocument(filters).toJson(QJsonDocument::Compact).toStdString()); !f.ok())
				notes << QString("Audio '%1': %2").arg(key, QString::fromStdString(f.error.message));
			const Status s = mixer_->setDevice(i.key, o.contains("deviceId") ? o.value("deviceId").toString().toStdString() : (key == "desktop" ? "default" : ""));
			if (!s.ok())
				notes << QString("Audio '%1': %2").arg(key, QString::fromStdString(s.error.message));
		}
		publishAudio();
		emit audioChanged();
	}
	selected_.clear();
	return ok;
}

// ---- lifecycle ------------------------------------------------------------------------------

void StudioController::loadActive(QStringList &notes)
{
	const LoadResult app = getup::storage::loadJson(QDir(dataDir_).filePath("config/app.json"));
	if (!app.note.isEmpty())
		notes << app.note;
	setupPending_ = app.missing || app.doc.value("setupPending").toBool(); // a file from before there was a setup does not have it
	auto resolve = [](getup::storage::Library &L, const QString &wanted) {
		const auto all = L.list();
		for (const auto &e : all)
			if (e.id == wanted)
				return wanted;
		if (!all.isEmpty())
			return all.first().id;
		return L.create("Default", {}); // empty when it cannot be written: the first autosave tries again and reports it
	};
	activeProfile_ = resolve(*profilesLib_, app.doc.value("activeProfile").toString());
	activeCollection_ = resolve(*collectionsLib_, app.doc.value("activeCollection").toString());
	applyProfile(activeProfile_, notes);
	applyCollection(activeCollection_, notes);
	loadHotkeys(app.doc.value("hotkeys").toObject());
}

QString StudioController::clipsPath() const { return QDir(dataDir_).filePath("state/recordings.json"); }

void StudioController::loadClips(QStringList &notes)
{
	const LoadResult r = getup::storage::loadJson(clipsPath());
	if (!r.note.isEmpty())
		notes << r.note;
	for (const QJsonValue &v : r.doc.value("clips").toArray())
		if (const QVariantMap c = v.toObject().toVariantMap(); QDir::isAbsolutePath(c["path"].toString()))
			clips_.append(c);
	refreshClips();
}

void StudioController::saveClips()
{
	if (!persistReady_ || shutDown_)
		return;
	QJsonArray list;
	for (const QVariant &v : clips_) {
		QVariantMap c = v.toMap();
		c.remove("name"); // both follow from the path
		c.remove("missing");
		list.append(QJsonObject::fromVariantMap(c));
	}
	if (QString why; !getup::storage::saveJson(clipsPath(), {{"clips", list}}, &why))
		setNotice({"The list of saved replays could not be updated: " + why});
}

void StudioController::initPersistence()
{
	loading_ = true;
	QDir().mkpath(QDir(dataDir_).filePath("state"));
	instanceLock_ = std::make_unique<QLockFile>(QDir(dataDir_).filePath("state/instance.lock"));
	instanceLock_->setStaleLockTime(0); // no age limit (Qt never renews it, so a live GetUp would lose it after 30 s); a lock of a dead process is still taken over
	if (!instanceLock_->tryLock(0)) {
		// Two writers on one folder would overwrite each other's autosaves: this window runs with defaults and saves nothing.
		instanceLock_.reset();
		resetProfileDefaults();
		if (auto first = studio_->createScene("Scene 1"); first)
			studio_->setProgramScene(*first.value);
		loading_ = false;
		setNotice({"GetUp is already open with this saved setup. This window starts empty and nothing in it will be saved."});
		emit streamChanged();
		emit streamSettingsChanged();
		emit recordingChanged();
		emit videoChanged();
		return;
	}
	collectionsLib_ = std::make_unique<getup::storage::Library>(QDir(dataDir_).filePath("config/collections"), "collection");
	profilesLib_ = std::make_unique<getup::storage::Library>(QDir(dataDir_).filePath("config/profiles"), "profile");
	vault_ = std::make_unique<getup::storage::Vault>(QDir(dataDir_).filePath("vault"));
	QStringList notes;
	const QString marker = QDir(dataDir_).filePath("state/session.json");
	const LoadResult last = getup::storage::loadJson(marker);
	const bool crashed = last.ok && last.doc.value("running").toBool();
	startLog(crashed);
	if (crashed)
		notes << "GetUp did not close normally last time. Your scenes and settings were restored from the last autosave.";
	getup::storage::saveJson(marker, {{"running", true}, {"startedAt", QDateTime::currentDateTimeUtc().toString(Qt::ISODate)}});
	if (!startupNote_.isEmpty())
		notes << startupNote_;
	loadActive(notes);
	loadClips(notes);
	loading_ = false;
	persistReady_ = true;
	saveAppDoc();
	refreshLibraries();
	setNotice(notes);
	emit streamChanged();
	emit streamSettingsChanged();
	emit recordingChanged();
	emit videoChanged();
}

void StudioController::saveNow()
{
	if (!persistReady_ || loading_ || !studio_ || !collectionsLib_)
		return;
	saveTimer_.stop();
	QString err, fail;
	auto save = [&](getup::storage::Library &L, QString &id, QJsonObject doc, const QVariantList &known) {
		for (const QVariant &e : known) // with its name the document is complete: a file that was deleted meanwhile is written again
			if (e.toMap()["id"].toString() == id)
				doc["name"] = e.toMap()["name"].toString();
		if (id.isEmpty()) { // it could not be created when GetUp started
			id = L.create("Default", doc, &err);
			appDirty_ = true;
			refreshLibraries();
		}
		if (id.isEmpty() || !L.save(id, doc, &err))
			fail = err;
	};
	save(*collectionsLib_, activeCollection_, collectionDoc(), collectionList_);
	save(*profilesLib_, activeProfile_, profileDoc(), profileList_);
	const bool app = !appDirty_ || saveAppDoc();
	if (!fail.isEmpty())
		setSaving("failed", fail);
	else if (app)
		setSaving("saved");
}

// One screen, not the desktop: with two monitors the middle of the desktop is between them.
QVariantMap StudioController::centredPlace(QSize size) const
{
	const QRect room = QGuiApplication::primaryScreen()->availableGeometry();
	if (size.isEmpty())
		size = QSize(1280, 720).boundedTo(room.size() * 0.92);
	size = size.boundedTo(room.size()).expandedTo({940, 480}); // the minimum size in Main.qml stays a hard floor
	return {{"x", qMax(room.x(), room.x() + (room.width() - size.width()) / 2)}, {"y", qMax(room.y(), room.y() + (room.height() - size.height()) / 2)},
		{"width", size.width()}, {"height", size.height()}};
}

// Anything that cannot be used as it was saved is left out, so the default applies: a window on a screen that is gone opens centred.
QVariantMap StudioController::savedLayout()
{
	const QJsonObject o = getup::storage::loadJson(appDocPath()).doc.value("layout").toObject();
	auto number = [&](const char *key) { return qBound(-100000, o.value(key).toInt(), 100000); };
	const QRect want(number("x"), number("y"), number("width"), number("height"));
	QVariantMap place = centredPlace(want.size());
	if (want.isValid())
		for (const QScreen *s : QGuiApplication::screens())
			if (const QRect bar = s->availableGeometry() & QRect(want.x(), want.y() - 30, want.width(), 30); bar.width() >= 100 && bar.height() >= 10) // enough title bar to drag it by
				place = {{"x", want.x()}, {"y", want.y()}, {"width", want.width()}, {"height", want.height()}};
	layout_.insert(place);
	for (const char *key : {"leftWidth", "rightWidth"})
		if (number(key) > 0)
			layout_[key] = number(key);
	const std::pair<const char *, QStringList> tabs[] = {{"rightTab", {"sources", "inspector", "audio", "files"}}, {"filesTab", {"clips", "convert"}}};
	for (const auto &[key, known] : tabs)
		if (known.contains(o.value(key).toString()))
			layout_[key] = o.value(key).toString();
	layout_["maximized"] = o.value("maximized").toBool();
	return layout_;
}

void StudioController::setLayout(const QVariantMap &l)
{
	QVariantMap next = layout_;
	next.insert(l);
	if (next == layout_)
		return;
	layout_ = next;
	appDirty_ = true;
	markDirty();
}

void StudioController::shutdown()
{
	if (shutDown_)
		return;
	hotkeys_.reset(); // nothing may start or stop an output from here on
	saveNow(); // first: when Windows is shutting down it may not wait for the files below
	for (Destination &d : destinations_) // all at once: each one waits for its end when it is destroyed
		if (d.streamer->active())
			(void)d.streamer->stop();
	for (auto &r : recorder_) // the same
		if (r && r->active())
			(void)r->stop();
	for (auto &r : recorder_)
		r.reset(); // finishes a running recording
	if (replayBuffer_) { // a replay asked for just before closing still gets written and listed
		replayBuffer_->close();
		pollReplay();
	}
	shutDown_ = true;
	saveTimer_.stop();
	if (persistReady_)
		getup::storage::saveJson(QDir(dataDir_).filePath("state/session.json"), {{"running", false}});
	logTimer_.stop();
	writeLog();
	logFile_.close();
	instanceLock_.reset(); // after the marker: the next instance must see a finished session
}

void StudioController::setNotice(const QStringList &parts)
{
	const QString n = summarize(parts);
	if (n == notice_)
		return;
	notice_ = n;
	emit noticeChanged();
}

QString StudioController::suggestedExportUrl(const QString &kind, const QString &id) const
{
	QString name = (kind == "profile" ? profilesLib_ : collectionsLib_) ? (kind == "profile" ? *profilesLib_ : *collectionsLib_).load(id).doc.value("name").toString() : QString();
	name.replace(QRegularExpression("[\\\\/:*?\"<>|]"), "_"); // a file name, whatever the user called it
	return QUrl::fromLocalFile(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + "/GetUp " + (name.isEmpty() ? kind : name) + ".json").toString();
}

void StudioController::dismissNotice() { setNotice({}); }

void StudioController::refreshLibraries()
{
	auto build = [](getup::storage::Library &L, const QString &active) {
		QVariantList out;
		for (const auto &e : L.list())
			out.append(QVariantMap{{"id", e.id}, {"name", e.name}, {"active", e.id == active}});
		return out;
	};
	collectionList_ = build(*collectionsLib_, activeCollection_);
	profileList_ = build(*profilesLib_, activeProfile_);
	emit libraryChanged();
}

void StudioController::storeStreamSecrets()
{
	if (!persistReady_ || activeProfile_.isEmpty())
		return;
	const Destination &d = destination();
	const QString server = d.service.isEmpty() || (d.service == getup::kTikTok && d.server.contains('?')) ? d.server : d.customServer;
	QStringList problems;
	auto store = [&](const QString &ref, const QString &secret, const QString &what) {
		QString err;
		if (secret.isEmpty() && !vault_->remove(ref))
			problems << what + " could not be deleted from this computer. Try again.";
		else if (!secret.isEmpty() && !vault_->store(ref, secret.toUtf8(), &err))
			problems << what + " could not be saved and will be forgotten when you close GetUp: " + err;
	};
	store(keyRef(activeProfile_, d.id), d.key, "The stream key");
	store(serverRef(activeProfile_, d.id), server.contains('?') ? server : QString(), "The server address");
	if (!problems.isEmpty())
		setNotice(problems);
}

void StudioController::forgetSecrets(const QString &destinationId)
{
	if (!persistReady_ || activeProfile_.isEmpty())
		return;
	const bool key = vault_->remove(keyRef(activeProfile_, destinationId)), server = vault_->remove(serverRef(activeProfile_, destinationId));
	if (!key || !server)
		setNotice({"The stream key of the removed destination could not be deleted from this computer. It goes when you delete this profile."});
}

// ---- collections and profiles ---------------------------------------------------------------

namespace {
Status fail(const QString &msg) { return Status{Error{"library", msg.toStdString(), {}}}; }
} // namespace

void StudioController::librarySwitch(const QString &kind, const QString &id)
{
	if (kind != "collection" && kind != "profile")
		return;
	if (!persistReady_)
		return report(fail("Saved setups are not available in this window."));
	const bool isProfile = kind == "profile";
	if (id == (isProfile ? activeProfile_ : activeCollection_))
		return;
	if (streaming_.value("state").toString() != "idle" || recording_.value("state").toString() != "idle" || replay_.value("state").toString() != "idle")
		return report(fail("Stop the recording, the replay buffer and the stream before switching."));
	if (!lib(kind).list().isEmpty() && std::none_of(lib(kind).list().begin(), lib(kind).list().end(), [&](const auto &e) { return e.id == id; }))
		return report(fail("Unknown " + kind + "."));
	saveNow();
	QStringList notes;
	loading_ = true;
	if (isProfile) {
		activeProfile_ = id;
		applyProfile(id, notes);
		refresh(); // a profile can change the canvas
	} else {
		activeCollection_ = id;
		closeProjectors(); // their scenes are about to be replaced; ids can repeat across collections
		applyCollection(id, notes);
	}
	loading_ = false;
	saveAppDoc();
	refreshLibraries();
	setNotice(notes);
	report({});
	emit streamChanged();
	emit streamSettingsChanged();
	emit recordingChanged();
	emit videoChanged();
}

void StudioController::libraryCreate(const QString &kind, const QString &name)
{
	if (kind != "collection" && kind != "profile")
		return;
	if (!persistReady_)
		return report(fail("Saved setups are not available in this window."));
	QString err;
	const QString id = lib(kind).create(name, {}, &err);
	if (id.isEmpty())
		return report(fail(err));
	librarySwitch(kind, id); // like OBS, a new one becomes the active one
	if (kind == "profile") { // a new profile starts from defaults, so it has no key; make that explicit on disk
		saveAppDoc();
	}
	refreshLibraries();
}

void StudioController::libraryDuplicate(const QString &kind, const QString &id, const QString &name)
{
	if (kind != "collection" && kind != "profile")
		return;
	if (!persistReady_)
		return report(fail("Saved setups are not available in this window."));
	if (id == (kind == "profile" ? activeProfile_ : activeCollection_))
		saveNow(); // copy what is on screen, not the last autosave
	QString err;
	const QString copy = lib(kind).duplicate(id, name, &err);
	if (copy.isEmpty())
		return report(fail(err));
	if (kind == "profile")
		for (QString ref : vault_->refsOf(id))
			if (const auto secret = vault_->load(ref))
				vault_->store(ref.replace(id, copy), *secret);
	refreshLibraries();
	report({});
}

void StudioController::libraryRename(const QString &kind, const QString &id, const QString &name)
{
	if (kind != "collection" && kind != "profile")
		return;
	if (!persistReady_)
		return report(fail("Saved setups are not available in this window."));
	QString err;
	if (!lib(kind).rename(id, name, &err))
		return report(fail(err));
	refreshLibraries();
	report({});
}

void StudioController::libraryDelete(const QString &kind, const QString &id)
{
	if (kind != "collection" && kind != "profile")
		return;
	if (!persistReady_)
		return report(fail("Saved setups are not available in this window."));
	const auto all = lib(kind).list();
	if (all.size() < 2)
		return report(fail("Keep at least one " + kind + "; create another one first."));
	if (id == (kind == "profile" ? activeProfile_ : activeCollection_)) {
		QString other;
		for (const auto &e : all)
			if (e.id != id) { other = e.id; break; }
		librarySwitch(kind, other);
		if ((kind == "profile" ? activeProfile_ : activeCollection_) == id) // the switch was refused (output running)
			return;
	}
	QString err;
	if (!lib(kind).remove(id, &err))
		return report(fail(err));
	if (kind == "profile")
		for (const QString &ref : vault_->refsOf(id))
			vault_->remove(ref);
	refreshLibraries();
	report({});
}

void StudioController::libraryExport(const QString &kind, const QString &id, const QString &path)
{
	if (kind != "collection" && kind != "profile")
		return;
	if (!persistReady_)
		return report(fail("Saved setups are not available in this window."));
	if (id == (kind == "profile" ? activeProfile_ : activeCollection_))
		saveNow();
	QString err;
	if (!lib(kind).exportTo(id, localPath(path), &err))
		return report(fail(err));
	report({});
	message_ = "Exported to " + QDir::toNativeSeparators(localPath(path)) + (kind == "profile" ? " (the stream key is never exported)." : ".");
	emit stateChanged();
}

void StudioController::libraryImport(const QString &kind, const QString &path)
{
	if (kind != "collection" && kind != "profile")
		return;
	if (!persistReady_)
		return report(fail("Saved setups are not available in this window."));
	QString err;
	const QString id = lib(kind).importFrom(localPath(path), &err);
	if (id.isEmpty())
		return report(fail(err));
	refreshLibraries();
	report({});
	message_ = "Imported as '" + lib(kind).load(id).doc.value("name").toString() + "'. Choose it in the list to use it.";
	emit stateChanged();
}
