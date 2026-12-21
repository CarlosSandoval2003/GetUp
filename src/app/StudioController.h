#pragma once
#include "Audio.h"
#include "ObsRuntime.h"
#include "Preview.h"
#include "Recorder.h"
#include "Storage.h"
#include "Streamer.h"
#include "Vault.h"
#include "Studio.h"

#include <QDir>
#include <QLockFile>
#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <QStringList>
#include <QVariantMap>
#include <QJsonObject>
#include <memory>

class PreviewHost;

// Typed adapter between the engine and QML (PLAN 2.2 AppController). Runs on the Qt main thread,
// which is the engine's single owner thread for now. QML sees only DTO snapshots (ids, names,
// flags), never libobs handles. Selecting a scene cuts it to program: until Studio Mode exists the
// edited scene is the one on air, so what the preview shows is what is being edited.
class StudioController : public QObject {
	Q_OBJECT
	Q_PROPERTY(bool engineReady READ engineReady NOTIFY stateChanged)
	Q_PROPERTY(QString engineError READ engineError NOTIFY stateChanged)
	Q_PROPERTY(QString message READ message NOTIFY stateChanged)
	Q_PROPERTY(QVariantList scenes READ scenes NOTIFY stateChanged)
	Q_PROPERTY(QVariantList items READ items NOTIFY stateChanged)
	// Selected item of the on-air scene as {id, name, locked, sizeKnown, x, y, width, height, rotation,
	// cropLeft/Top/Right/Bottom}; empty map when nothing is selected. Size is in canvas pixels (after crop).
	Q_PROPERTY(QVariantMap selection READ selection NOTIFY stateChanged)
	Q_PROPERTY(QVariantList sourceKinds READ sourceKinds NOTIFY stateChanged)
	Q_PROPERTY(bool canUndo READ canUndo NOTIFY stateChanged)
	Q_PROPERTY(bool canRedo READ canRedo NOTIFY stateChanged)
	Q_PROPERTY(bool previewActive READ previewActive NOTIFY stateChanged)
	// Recording of what is on air. Own notify signal: it ticks twice a second while recording and must not
	// rebuild the scene and source lists. recording = {state: idle|starting|recording|stopping, seconds, bytes,
	// frames, dropped, path, error}; recordingSettings = {directory, filenameFormat, container, videoEncoder,
	// audioEncoder, videoBitrate, audioBitrate}.
	Q_PROPERTY(QVariantMap recording READ recording NOTIFY recordingChanged)
	Q_PROPERTY(QVariantMap recordingSettings READ recordingSettings NOTIFY recordingChanged)
	// Not CONSTANT: QML gets `studio` before start() fills them, and a constant property never notifies.
	// Streaming to one RTMP(S) server. streaming = {state: idle|connecting|live|reconnecting|stopping, seconds, bytes, kbps,
	// frames, dropped, congestion, reconnects, error, host}; streamSettings = {service, server, hasKey, videoEncoder,
	// audioEncoder, videoBitrate, audioBitrate, delay, retries, warning}. The key is write-only: it is never read back into
	// QML and, until the credential vault exists (E4), it lives in memory only. streamServices = preset names;
	// streamServers = [{label, value}] of the chosen preset.
	Q_PROPERTY(QVariantMap streaming READ streaming NOTIFY streamChanged)
	Q_PROPERTY(QVariantMap streamSettings READ streamSettings NOTIFY streamChanged)
	Q_PROPERTY(QStringList streamServices READ streamServices NOTIFY streamChanged)
	Q_PROPERTY(QVariantList streamServers READ streamServers NOTIFY streamChanged)
	// Saved setup. collections / profiles = [{id, name, active}]. A collection is the scenes, sources and mixer; a profile is the
	// recording and stream settings. Both autosave 1.5 s after a change and on exit; the stream key goes to a DPAPI vault, never
	// to a document. `notice` is a sentence about what loading did (crash recovery, restored backup, left-out sources) until dismissed.
	// Canvas and frame rate of this profile: {width, height, fps} (fps is one of videoFpsChoices' values). Applied immediately
	// when nothing is recording or streaming; libobs rescales every scene item with the canvas height, so layouts keep their proportions.
	Q_PROPERTY(QVariantMap videoSettings READ videoSettings NOTIFY videoChanged)
	Q_PROPERTY(QVariantList videoFpsChoices READ videoFpsChoices CONSTANT)
	Q_PROPERTY(QVariantList collections READ collections NOTIFY libraryChanged)
	Q_PROPERTY(QVariantList profiles READ profiles NOTIFY libraryChanged)
	Q_PROPERTY(QString notice READ notice NOTIFY noticeChanged)
	Q_PROPERTY(QString dataFolder READ dataFolder CONSTANT)
	Q_PROPERTY(QVariantList videoEncoders READ videoEncoders NOTIFY recordingChanged)
	Q_PROPERTY(QVariantList audioEncoders READ audioEncoders NOTIFY recordingChanged)
	// Global audio inputs (desktop, microphone). audioKeys is fixed after start(); audio = {key: {label, deviceId,
	// state: off|present|missing, muted, volumeDb (<= -60 means -inf)}} is a map so a fader drag never rebuilds delegates. audioLevels = {key: {magL, magR, peakL, peakR, channels,
	// receiving}} in dB (-100 = silence), refreshed at 30 Hz from the engine's atomics only while a strip captures.
	Q_PROPERTY(QStringList audioKeys READ audioKeys NOTIFY audioKeysChanged)
	Q_PROPERTY(QVariantMap audio READ audio NOTIFY audioChanged)
	Q_PROPERTY(QVariantMap audioLevels READ audioLevels NOTIFY audioLevelsChanged)
	Q_PROPERTY(QString audioError READ audioError NOTIFY audioChanged)
public:
	explicit StudioController(QObject *parent = nullptr);
	// Members are declared so they die in the right order: preview, then studio, then runtime.

	// Starts the engine from the staged runtime next to the executable. False = engineError() says why.
	bool start();
	void attachPreview(PreviewHost *host);

	bool engineReady() const { return studio_ != nullptr; }
	QString engineError() const { return engineError_; }
	QString message() const { return message_; }
	QVariantList scenes() const { return scenes_; }
	QVariantList items() const { return items_; }
	QVariantMap selection() const { return selection_; }
	QVariantMap recording() const { return recording_; }
	QVariantMap recordingSettings() const { return recSettings_; }
	QVariantMap videoSettings() const { return videoSettings_; }
	QVariantList videoFpsChoices() const;
	QVariantList collections() const { return collectionList_; }
	QVariantList profiles() const { return profileList_; }
	QString notice() const { return notice_; }
	QString dataFolder() const { return QDir::toNativeSeparators(dataDir_); }
	QVariantMap streaming() const { return streaming_; }
	QVariantMap streamSettings() const { return streamSettings_; }
	QStringList streamServices() const { return streamServices_; }
	QVariantList streamServers() const { return streamServers_; }
	QVariantList videoEncoders() const { return videoEncoders_; }
	QVariantList audioEncoders() const { return audioEncoders_; }
	QVariantList sourceKinds() const { return kinds_; }
	QStringList audioKeys() const { return audioKeys_; }
	QVariantMap audio() const { return audio_; }
	QVariantMap audioLevels() const { return levels_; }
	QString audioError() const { return audioError_; }
	bool canUndo() const { return studio_ && studio_->canUndo(); }
	bool canRedo() const { return studio_ && studio_->canRedo(); }
	bool previewActive() const { return preview_ != nullptr; }
	// Frames drawn by the native display so far (0 without a preview); used by the self-test.
	quint64 previewDraws() const { return preview_ ? preview_->drawCount() : 0; }

	Q_INVOKABLE void addScene(const QString &name);
	Q_INVOKABLE void selectScene(const QString &id);
	Q_INVOKABLE void duplicateScene(const QString &id);
	Q_INVOKABLE void deleteScene(const QString &id);
	Q_INVOKABLE void addSource(const QString &kindKey, const QString &name); // classes without a target (color)
	// Current targets of a capture class (display / window / video_device) as [{label, value}]; placeholders
	// removed. Synchronous on the owner thread: DirectShow can take a moment.
	Q_INVOKABLE QVariantList targets(const QString &kindKey);
	// Adds a capture of `value` (the module's stable id, not the label) to the on-air scene.
	Q_INVOKABLE void addCapture(const QString &kindKey, const QString &value, const QString &label);
	Q_INVOKABLE void removeItem(const QString &itemId);
	Q_INVOKABLE void setVisible(const QString &itemId, bool visible);
	Q_INVOKABLE void setLocked(const QString &itemId, bool locked);
	Q_INVOKABLE void moveItem(const QString &itemId, int direction); // +1 up, -1 down
	Q_INVOKABLE void selectItem(const QString &itemId); // "" clears
	// Applies only the keys present in `g` (x, y, width, height, rotation, cropLeft/Top/Right/Bottom) as ONE
	// undoable edit. width/height are canvas pixels after crop; a crop change alone keeps the scale.
	Q_INVOKABLE void setGeometry(const QString &itemId, const QVariantMap &g);
	Q_INVOKABLE void renameSource(const QString &itemId, const QString &name); // not undoable (structure edit)
	// Editable settings of the item's source as [{name,label,description,type,visible,enabled,min,max,step,
	// value,editableList,choices:[{label,value,disabled,placeholder}]}]. Queries the module: may be slow for devices.
	Q_INVOKABLE QVariantList properties(const QString &itemId);
	Q_INVOKABLE void setSourceProperty(const QString &itemId, const QString &name, const QString &value);
	// Devices the module lists now for a strip, as [{label, value}] ("default" first). Also refreshes the missing-device state.
	Q_INVOKABLE QVariantList audioDevices(const QString &key);
	Q_INVOKABLE void setAudioDevice(const QString &key, const QString &deviceId); // "" = off: nothing is captured
	Q_INVOKABLE void setAudioMuted(const QString &key, bool muted);
	Q_INVOKABLE void setAudioVolume(const QString &key, double db);
	Q_INVOKABLE void restartAudio(const QString &key); // manual retry: reopens the device
	Q_INVOKABLE void startRecording(); // records the on-air scene with recordingSettings
	Q_INVOKABLE void stopRecording();
	// key: directory | filenameFormat | container | videoEncoder | audioEncoder | videoBitrate | audioBitrate.
	// Refused while recording (the running output keeps its own settings).
	Q_INVOKABLE void setRecordingSetting(const QString &key, const QVariant &value);
	Q_INVOKABLE void startStreaming(); // deliberate: only ever called from the Go live button
	Q_INVOKABLE void stopStreaming();
	// key: service | server | key | videoEncoder | audioEncoder | videoBitrate | audioBitrate | delay | retries. Refused while streaming.
	Q_INVOKABLE void setVideoSetting(const QString &key, const QVariant &value); // width | height | fps | size ("WxH")
	Q_INVOKABLE void setStreamSetting(const QString &key, const QVariant &value);
	// kind: "collection" | "profile". Create/duplicate/rename/delete/switch/export/import with the reason in `message` when refused.
	// Switching and deleting the active one are refused while recording or streaming.
	Q_INVOKABLE void libraryCreate(const QString &kind, const QString &name);
	Q_INVOKABLE void libraryDuplicate(const QString &kind, const QString &id, const QString &name);
	Q_INVOKABLE void libraryRename(const QString &kind, const QString &id, const QString &name);
	Q_INVOKABLE void libraryDelete(const QString &kind, const QString &id);
	Q_INVOKABLE void librarySwitch(const QString &kind, const QString &id);
	Q_INVOKABLE void libraryExport(const QString &kind, const QString &id, const QString &path);
	Q_INVOKABLE void libraryImport(const QString &kind, const QString &path);
	Q_INVOKABLE QString suggestedExportUrl(const QString &kind, const QString &id) const; // file:// URL in Documents for the save dialog
	Q_INVOKABLE void dismissNotice();
	Q_INVOKABLE void saveNow(); // writes the active collection and profile now (the autosave calls this)
	void setDataDir(const QString &dir) { dataDir_ = dir; } // before start(); default is the user's local app data
	void shutdown(); // final save and the clean-exit marker; idempotent
	~StudioController() override;
	Q_INVOKABLE void undo();
	Q_INVOKABLE void redo();

signals:
	void stateChanged();
	void recordingChanged();
	void libraryChanged();
	void videoChanged();
	void noticeChanged();
	void streamChanged();
	void audioChanged();
	void audioKeysChanged();
	void audioLevelsChanged();

private:
	void report(const getup::obs::Status &s);
	void refresh();

	std::unique_ptr<getup::obs::ObsRuntime> runtime_;
	std::unique_ptr<getup::obs::Studio> studio_;
	std::unique_ptr<getup::obs::AudioMixer> mixer_;  // after the studio, before the runtime
	std::unique_ptr<getup::obs::Recorder> recorder_; // finalizes an active file before the studio and runtime go
	std::unique_ptr<getup::obs::Streamer> streamer_; // stops the stream before the recorder, studio and runtime go
	std::unique_ptr<getup::obs::Preview> preview_; // destroyed before recorder_, studio_ and runtime_ (declared after them)
	void pollRecording();
	void pollStream();
	getup::obs::Status applyRecordingSetting(const QString &key, const QVariant &value); // validation + state, no report/emit
	getup::obs::Status applyVideo(const QVariantMap &next);
	getup::obs::Status applyVideoSetting(const QString &key, const QVariant &value);
	getup::obs::Status applyStreamSetting(const QString &key, const QVariant &value);
	// persistence (StudioPersistence.cpp)
	void initPersistence();
	void markDirty();
	void resetProfileDefaults();
	QJsonObject profileDoc() const;
	QJsonObject collectionDoc() const;
	void applyProfile(const QString &id, QStringList &notes);
	bool applyCollection(const QString &id, QStringList &notes);
	void loadActive(QStringList &notes);
	void storeStreamKey();
	void setNotice(const QStringList &parts);
	void refreshLibraries();
	getup::storage::Library &lib(const QString &kind) { return kind == "profile" ? *profilesLib_ : *collectionsLib_; }
	void publishStreamSettings();
	void pollAudio();                  // 30 Hz: levels; every 2 s also re-checks that chosen devices still exist
	void reportAudio(const getup::obs::Status &s); // message + republish, without rebuilding the scene lists
	void publishAudio();               // rebuild `audio` from the mixer
	QTimer audioTimer_;
	int audioTicks_ = 0;
	QVariantMap audio_;
	QStringList audioKeys_;
	QVariantMap levels_;
	QString audioError_;
	QTimer recTimer_, streamTimer_, saveTimer_;
	QString dataDir_, activeCollection_, activeProfile_, notice_;
	QVariantList collectionList_, profileList_;
	QVariantMap videoSettings_{{"width", 1920}, {"height", 1080}, {"fps", "60"}};
	std::unique_ptr<getup::storage::Library> collectionsLib_, profilesLib_;
	std::unique_ptr<getup::storage::Vault> vault_;
	std::unique_ptr<QLockFile> instanceLock_; // one GetUp per data folder; a second one runs without saving
	bool loading_ = false, persistReady_ = false, shutDown_ = false;
	QVariantMap streaming_, streamSettings_;
	QStringList streamServices_;
	QVariantList streamServers_;
	QString streamService_, streamServer_, customServer_, streamKey_;
	QVariantMap recording_, recSettings_;
	QVariantList videoEncoders_, audioEncoders_;
	// The on-air item with this id (and its source), or false. Selection and edits only ever address the on-air scene.
	bool findItem(const getup::obs::Id &id, getup::obs::ItemInfo &item, getup::obs::SourceInfo &source) const;

	QString engineError_, message_;
	QVariantList scenes_, items_, kinds_;
	QVariantMap selection_;
	getup::obs::Id selected_;
};
