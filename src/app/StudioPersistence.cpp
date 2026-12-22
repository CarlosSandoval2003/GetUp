// Saved setup of StudioController: profile (settings) and scene collection documents, the stream-key vault, autosave and
// the clean-exit marker. Documents never contain the key; see storage/Storage.h for the file guarantees.
#include <QJsonArray>
#include "StudioController.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QFile>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrl>

using namespace getup::obs;
using getup::storage::LoadResult;

namespace {
const char *const kRecordingKeys[] = {"directory", "filenameFormat", "container", "videoEncoder", "audioEncoder", "videoBitrate", "audioBitrate", "tracks", "replaySeconds"};
const char *const kStreamNumberKeys[] = {"videoEncoder", "audioEncoder", "videoBitrate", "audioBitrate", "delay", "retries"};

QString keyRef(const QString &profileId) { return "stream-" + profileId; }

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
	if (persistReady_ && !loading_ && !shutDown_)
		saveTimer_.start();
}

void StudioController::resetProfileDefaults()
{
	recSettings_ = {{"directory", QDir::toNativeSeparators(QStandardPaths::writableLocation(QStandardPaths::MoviesLocation) + "/GetUp")},
			{"filenameFormat", "%CCYY-%MM-%DD %hh-%mm-%ss"},
			{"container", "mkv"},
			{"videoEncoder", "obs_x264"},
			{"audioEncoder", "ffmpeg_aac"},
			{"videoBitrate", 6000},
			{"audioBitrate", 160},
			{"tracks", 1},
			{"replaySeconds", 30}};
	streamSettings_ = {{"videoEncoder", "obs_x264"}, {"audioEncoder", "ffmpeg_aac"}, {"videoBitrate", 6000}, {"audioBitrate", 160}, {"delay", 0}, {"retries", 20}};
	applyVideo({{"width", 1920}, {"height", 1080}, {"fps", "60"}}); // outputs are idle whenever a profile loads
	streamService_.clear();
	streamServer_.clear();
	customServer_.clear();
	streamKey_.clear();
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
	stream["service"] = streamService_;
	stream["server"] = streamServer_;
	stream["customServer"] = streamService_.isEmpty() ? streamServer_ : customServer_;
	const QJsonObject video{{"width", videoSettings_["width"].toInt()}, {"height", videoSettings_["height"].toInt()}, {"fps", videoSettings_["fps"].toString()}};
	return {{"recording", rec}, {"stream", stream}, {"video", video}}; // no key: it lives in the vault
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
		customServer_ = st.value("customServer").toString();
		streamServer_ = customServer_;
		if (st.contains("service") && !st.value("service").toString().isEmpty()) {
			if (applyStreamSetting("service", st.value("service").toString()).ok()) { // picks the first server of the preset
				const QString server = st.value("server").toString();
				for (const QVariant &o : streamServers_)
					if (o.toMap().value("value").toString() == server)
						streamServer_ = server;
			} else {
				bad << "service";
			}
		}
		if (!bad.isEmpty())
			notes << QString("Some saved settings were not valid on this computer and were reset: %1.").arg(bad.join(", "));
	}
	QString why;
	if (const auto key = vault_->load(keyRef(id), &why))
		streamKey_ = QString::fromUtf8(*key);
	else if (!why.isEmpty())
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
	auto resolve = [&](getup::storage::Library &L, const QString &wanted, const char *what) {
		const auto all = L.list();
		for (const auto &e : all)
			if (e.id == wanted)
				return wanted;
		if (!all.isEmpty())
			return all.first().id;
		QString err;
		const QString id = L.create("Default", {}, &err);
		if (id.isEmpty())
			notes << QString("Your %1 cannot be saved: %2").arg(what, err);
		return id;
	};
	activeProfile_ = resolve(*profilesLib_, app.doc.value("activeProfile").toString(), "profile");
	activeCollection_ = resolve(*collectionsLib_, app.doc.value("activeCollection").toString(), "scenes");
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
	if (dataDir_.isEmpty())
		dataDir_ = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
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
	if (last.ok && last.doc.value("running").toBool())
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
	emit recordingChanged();
	emit videoChanged();
}

void StudioController::saveNow()
{
	if (!persistReady_ || loading_ || !studio_ || !collectionsLib_)
		return;
	saveTimer_.stop();
	QString err, fail;
	if (!activeCollection_.isEmpty() && !collectionsLib_->save(activeCollection_, collectionDoc(), &err))
		fail = err;
	if (!activeProfile_.isEmpty() && !profilesLib_->save(activeProfile_, profileDoc(), &err))
		fail = err;
	const QString failed = fail.isEmpty() ? QString() : "Your changes could not be saved: " + fail;
	if (!fail.isEmpty() && notice_ != failed)
		setNotice({failed});
}

void StudioController::shutdown()
{
	if (shutDown_)
		return;
	hotkeys_.reset(); // nothing may start or stop an output from here on
	if (replayBuffer_) { // a replay asked for just before closing still gets written and listed
		replayBuffer_->close();
		pollReplay();
	}
	saveNow();
	shutDown_ = true;
	saveTimer_.stop();
	if (persistReady_)
		getup::storage::saveJson(QDir(dataDir_).filePath("state/session.json"), {{"running", false}});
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

void StudioController::storeStreamKey()
{
	if (!persistReady_ || activeProfile_.isEmpty())
		return;
	QString err;
	if (streamKey_.isEmpty())
		vault_->remove(keyRef(activeProfile_));
	else if (!vault_->store(keyRef(activeProfile_), streamKey_.toUtf8(), &err))
		setNotice({"The stream key could not be saved and will be forgotten when you close GetUp: " + err});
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
		if (const auto key = vault_->load(keyRef(id)))
			vault_->store(keyRef(copy), *key);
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
		vault_->remove(keyRef(id));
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
