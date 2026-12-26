#pragma once
#include "Audio.h"
#include "GlobalHotkeys.h"
#include "ObsRuntime.h"
#include "Preview.h"
#include "Recorder.h"
#include "Remux.h"
#include "ReplayBuffer.h"
#include "Projector.h"
#include "VirtualCam.h"
#include "Storage.h"
#include "Streamer.h"
#include "Vault.h"
#include "Studio.h"

#include <QDeadlineTimer>
#include <QDir>
#include <QLockFile>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QUrl>
#include <QFile>
#include <QUrl>
#include <QVariantList>
#include <QStringList>
#include <QVariantMap>
#include <QJsonObject>
#include <functional>
#include <memory>

class PreviewHost;

// {id, name, locked, sizeKnown, sourceWidth/Height, x, y, width, height, rotation, flipX/Y, crop*} of an item, canvas pixels.
QVariantMap selectionMap(const getup::obs::ItemInfo &item, const getup::obs::SourceInfo &source);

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
	Q_PROPERTY(QVariantMap selection READ selection NOTIFY selectionChanged)
	Q_PROPERTY(QVariantList sourceKinds READ sourceKinds NOTIFY stateChanged)
	// Transitions and Studio Mode. transition = {type, durationMs, cut (bool: duration does not apply)}; transitionTypes =
	// [{id, name}]. In Studio Mode a click on a scene puts it in Preview (not on air) and everything is edited there; the
	// Transition button sends Preview to Program with the transition and swaps them. scenes[] carry `preview` next to `program`.
	Q_PROPERTY(QVariantMap transition READ transition NOTIFY stateChanged)
	Q_PROPERTY(QVariantList transitionTypes READ transitionTypes NOTIFY stateChanged)
	Q_PROPERTY(bool studioMode READ studioMode NOTIFY stateChanged)
	// The vertical format of the same scenes, 1080x1920: {on, editing (the preview, the sources and the Inspector are about it, not about the
	// horizontal one)}. Each format has its own places and sizes; items and selection carry the ids of the format being edited.
	Q_PROPERTY(QVariantMap vertical READ vertical NOTIFY stateChanged)
	Q_PROPERTY(bool canUndo READ canUndo NOTIFY stateChanged)
	Q_PROPERTY(bool canRedo READ canRedo NOTIFY stateChanged)
	Q_PROPERTY(bool previewActive READ previewActive NOTIFY stateChanged)
	// Recording of what is on air. Own notify signal: it ticks twice a second while recording and must not
	// rebuild the scene and source lists. recording = {state: idle|starting|recording|paused|stopping, seconds, bytes,
	// frames, dropped, freeBytes, lowSpace, stalled, path, paths, error}: of the two files together when both formats are recorded, with the horizontal
	// one first. recordingSettings = {picture: horizontal|vertical|both, directory, filenameFormat, container, videoEncoder, audioEncoder, videoBitrate, audioBitrate}.
	Q_PROPERTY(QVariantMap recording READ recording NOTIFY recordingChanged)
	Q_PROPERTY(QVariantMap recordingSettings READ recordingSettings NOTIFY recordingChanged)
	// Replay buffer: keeps the last recordingSettings.replaySeconds of what is on air in memory; saveReplay() writes them to a
	// new file in the recording folder. replay = {state: idle|starting|buffering|stopping, buffered (seconds held), saving, saved, failed,
	// lastSaved, lastSeconds, error}. recordingSettings.replayMemoryMb is what a buffer with the current settings may take.
	Q_PROPERTY(QVariantMap replay READ replay NOTIFY replayChanged)
	// Saved replays, newest first: [{path, name, created (ISO, UTC), seconds, bytes, missing}]. Only files that were read back get in; kept in
	// state/recordings.json. missing = the file is not where it was saved (as of the last refreshClips()).
	Q_PROPERTY(QVariantList clips READ clips NOTIFY clipsChanged)
	// Copies of MKV recordings to MP4, in the order they were asked for: [{id, name, url, target, state: queued|working|done|failed|cancelled,
	// percent, note}]. target is the new file's name once done; note is the reason of a failure or what a cut recording was missing.
	Q_PROPERTY(QVariantList conversions READ conversions NOTIFY conversionsChanged)
	// Virtual camera: the program as a webcam for other programs. virtualCam = {state: idle|running|stopping, installed, error}.
	// `installed` is false until the DirectShow filter is registered once as administrator (virtualcam-install.bat in the runtime).
	Q_PROPERTY(QVariantMap virtualCam READ virtualCam NOTIFY virtualCamChanged)
	// Not CONSTANT: QML gets `studio` before start() fills them, and a constant property never notifies.
	// Streaming to one or more RTMP(S) servers, each on its own. destinations = [{id, name, enabled (Go live starts it), selected (the one
	// in streamSettings), problem (why it cannot start, "" when it can), text (its state in words), state: idle|connecting|live|reconnecting|stopping,
	// seconds, bytes, kbps, frames, dropped, congestion, reconnects, attempt, cancelling, error, outcome: "" | ended | failed (the last stream)}];
	// live = the server accepts what GetUp sends; whether the channel is public is only known on the service's page.
	// streaming = the destination that is furthest on, for "is anything streaming?": host names the active ones, outcome is failed if one failed.
	// streamSettings = {service, server, serverHidden, destination, name, hasKey, warning} of the selected destination and {videoEncoder,
	// audioEncoder, videoBitrate, audioBitrate, delay, retries, profileWarning} of all. The key is not in it (see revealStreamKey), nor what follows "?" in the address,
	// which can be a token (serverHidden says that there is something). streamServices = preset names; streamServers = [{label, value}] of the chosen preset.
	Q_PROPERTY(QVariantList destinations READ destinations NOTIFY streamChanged)
	// What Go live would put on the air, or what is on it. streamPlan = {count, kbps, fit: unknown|yes|tight|no, share (of the upload the user gave),
	// uploadText, encodings, crowded (more than the processor may do in time), encodingText, unready: [{id, name, problem}] (ticked, but cannot start), oneKbps (with it all share one encoding) and
	// fitKbps (with it they fit in the upload): 0 when there is nothing to offer; formatsText (who gets the horizontal and who the vertical picture); while streaming: loadText, skipped (since the start), overloaded}.
	Q_PROPERTY(QVariantMap streamPlan READ streamPlan NOTIFY streamChanged)
	Q_PROPERTY(QVariantMap streaming READ streaming NOTIFY streamChanged)
	Q_PROPERTY(QVariantMap streamSettings READ streamSettings NOTIFY streamSettingsChanged)
	Q_PROPERTY(QStringList streamServices READ streamServices NOTIFY streamSettingsChanged)
	Q_PROPERTY(QVariantList streamServers READ streamServers NOTIFY streamSettingsChanged)
	// Saved setup. collections / profiles = [{id, name, active}]. A collection is the scenes, sources and mixer; a profile is the
	// recording and stream settings. Both autosave 1.5 s after a change and on exit; the stream key goes to a DPAPI vault, never
	// to a document. `notice` is a sentence about what loading did (crash recovery, restored backup, left-out sources) until dismissed.
	// Canvas and frame rate of this profile: {width, height, fps} (fps is one of videoFpsChoices' values). Applied immediately
	// when nothing is recording or streaming; libobs rescales every scene item with the canvas height, so layouts keep their proportions.
	Q_PROPERTY(QVariantMap videoSettings READ videoSettings NOTIFY videoChanged)
	// Graphics adapter (a GetUp-wide setting, not per profile): {active, saved, activeName, choices:[{label,value}], restartNeeded}.
	// libobs fixes the adapter at startup, so a change is saved now and used at the next launch. Game capture only works when the
	// game and GetUp render on the same GPU.
	Q_PROPERTY(QVariantMap appearance READ appearance NOTIFY appearanceChanged) // preferences + Windows accessibility flags
	Q_PROPERTY(QVariantMap gpu READ gpu NOTIFY gpuChanged)
	Q_PROPERTY(QVariantList videoFpsChoices READ videoFpsChoices CONSTANT)
	Q_PROPERTY(QVariantList collections READ collections NOTIFY libraryChanged)
	Q_PROPERTY(QVariantList profiles READ profiles NOTIFY libraryChanged)
	Q_PROPERTY(QString notice READ notice NOTIFY noticeChanged)
	// Autosave: {state: saved | pending | failed | off (another window has this setup open), error}. error is why the last try failed and
	// stays until one works.
	Q_PROPERTY(QVariantMap saving READ saving NOTIFY savingChanged)
	Q_PROPERTY(QString dataFolder READ dataFolder CONSTANT)
	Q_PROPERTY(QUrl notices READ notices CONSTANT) // who made what GetUp carries, and the licenses (scripts/notices.py)
	Q_PROPERTY(QVariantList videoEncoders READ videoEncoders NOTIFY recordingChanged)
	Q_PROPERTY(QVariantList containers READ containers CONSTANT) // recording formats: [{key, label, multiTrack}]
	Q_PROPERTY(QVariantList audioEncoders READ audioEncoders NOTIFY recordingChanged)
	// Global audio inputs (desktop, microphone). audioKeys is fixed after start(); audio = {key: {label, deviceId,
	// state: off|present|missing, muted, volumeDb (<= -60 means -inf)}} is a map so a fader drag never rebuilds delegates. audioLevels = {key: {magL, magR, peakL, peakR, channels,
	// receiving}} in dB (-100 = silence), refreshed at 30 Hz from the engine's atomics only while a strip captures.
	Q_PROPERTY(QStringList audioKeys READ audioKeys NOTIFY audioKeysChanged)
	Q_PROPERTY(QVariantMap audio READ audio NOTIFY audioChanged)
	Q_PROPERTY(QVariantMap audioLevels READ audioLevels NOTIFY audioLevelsChanged)
	Q_PROPERTY(QString audioError READ audioError NOTIFY audioChanged)
	Q_PROPERTY(QString monitorDevice READ monitorDevice NOTIFY audioChanged)
	// Global shortcuts (StudioHotkeys.cpp): they also work while another program has the focus. hotkeyActions = [{id, label, group}], stable
	// until scenes change; hotkeys = {enabled, capturing (action id or ""), problemId, problem (why the last keys were refused), rows: {id: {keys,
	// note}}}. A note says why assigned keys are not active. Nothing is assigned until the user does it; going live has no shortcut on purpose.
	Q_PROPERTY(QVariantList hotkeyActions READ hotkeyActions NOTIFY hotkeyActionsChanged)
	Q_PROPERTY(QVariantMap hotkeys READ hotkeys NOTIFY hotkeysChanged)
public:
	explicit StudioController(QObject *parent = nullptr);
	// Members are declared so they die in the right order: preview, then studio, then runtime.

	// Starts the engine from the staged runtime next to the executable. False = engineError() says why.
	bool start();
	// Each one has a display for the horizontal and another for the vertical format.
	void attachPreview(PreviewHost *host, bool vertical);
	void attachProgram(PreviewHost *host, bool vertical); // shown in Studio Mode: always the program (what is on air)
	QVariantMap transition() const { return transition_; }
	QVariantList transitionTypes() const { return transitionTypes_; }
	bool studioMode() const { return studioMode_; }
	Q_INVOKABLE void setStudioMode(bool on);
	QVariantMap vertical() const { return {{"on", studio_ && studio_->vertical()}, {"editing", editVertical_}}; }
	Q_INVOKABLE void setVertical(bool on); // and shows it. Off keeps its arrangement
	Q_INVOKABLE void editVertical(bool on);
	Q_INVOKABLE void arrangeVertical(const QString &layout); // cameraAbove | fullGame | wholeGame, for the scene being edited
	Q_INVOKABLE void setTransition(const QString &typeId, int durationMs); // "" / -1 keep the current value
	Q_INVOKABLE void transitionToProgram();
	// Settings of the current transition type (swipe direction, stinger file, fade colour...): same property editor as sources.
	Q_INVOKABLE QVariantList transitionProperties();
	Q_INVOKABLE void setTransitionProperty(const QString &name, const QString &value); // Studio Mode: Preview -> Program with the transition, then swap
	// Pointer input on the native preview (device pixels of the surface, Qt::KeyboardModifiers as int): click selects the topmost
	// item under the pointer, drag moves it, a handle of the selected unrotated item resizes it (corners keep the aspect ratio,
	// Shift frees it), Ctrl turns snapping off. One undo step per gesture. Public so the self-test can drive it.
	void previewPress(double x, double y, int modifiers);
	void previewMove(double x, double y, int modifiers, bool pressed);
	void previewRelease(double x, double y, int modifiers);

	bool engineReady() const { return studio_ != nullptr; }
	QString engineError() const { return engineError_; }
	QString message() const { return message_; }
	QVariantList scenes() const { return scenes_; }
	QVariantList items() const { return items_; }
	QVariantMap selection() const { return selection_; }
	QVariantMap recording() const { return recording_; }
	QVariantMap recordingSettings() const;
	QVariantMap replay() const { return replay_; }
	QVariantList clips() const { return clips_; }
	QVariantMap virtualCam() const { return vcam_; }
	QVariantList conversions() const { return conversions_; }
	QVariantMap videoSettings() const { return videoSettings_; }
	QVariantMap gpu() const { return gpu_; }
	QVariantList videoFpsChoices() const;
	QVariantList collections() const { return collectionList_; }
	QVariantList profiles() const { return profileList_; }
	QString notice() const { return notice_; }
	QVariantMap saving() const { return saving_; }
	QString dataFolder() const { return QDir::toNativeSeparators(dataDir_); }
	QUrl notices() const;
	QVariantList destinations() const { return destinationList_; }
	QVariantMap streamPlan() const { return streamPlan_; }
	QVariantMap streaming() const { return streaming_; }
	QVariantMap streamSettings() const { return streamSettings_; }
	QStringList streamServices() const { return streamServices_; }
	QVariantList streamServers() const { return streamServers_; }
	QVariantList videoEncoders() const { return videoEncoders_; }
	QVariantList containers() const
	{
		QVariantList l;
		for (const auto &c : getup::obs::containers())
			l.append(QVariantMap{{"key", c.key}, {"label", c.label}, {"multiTrack", c.multiTrack}});
		return l;
	}
	QVariantList audioEncoders() const { return audioEncoders_; }
	QVariantList sourceKinds() const { return kinds_; }
	QStringList audioKeys() const { return audioKeys_; }
	QVariantMap audio() const { return audio_; }
	QVariantMap audioLevels() const { return levels_; }
	QString audioError() const { return audioError_; }
	bool canUndo() const { return studio_ && studio_->canUndo(); }
	bool canRedo() const { return studio_ && studio_->canRedo(); }
	bool previewActive() const { return edit_[editVertical_].display != nullptr; }
	// Frames drawn by the native display so far (0 without a preview); used by the self-test.
	quint64 previewDraws() const { return previewDraws(editVertical_); }
	quint64 previewDraws(bool vertical) const { return edit_[vertical].display ? edit_[vertical].display->drawCount() : 0; }

	Q_INVOKABLE void addScene(const QString &name);
	Q_INVOKABLE void selectScene(const QString &id);
	Q_INVOKABLE void duplicateScene(const QString &id);
	Q_INVOKABLE void deleteScene(const QString &id);
	Q_INVOKABLE void renameScene(const QString &id, const QString &name);
	Q_INVOKABLE void moveScene(const QString &id, int direction); // -1 earlier, +1 later in the list
	// how: flipH | flipV | fit | stretch | center | centerH | centerV. One undo step; the reason is in `message` when refused.
	Q_INVOKABLE void arrange(const QString &itemId, const QString &how);
	Q_INVOKABLE void addSource(const QString &kindKey, const QString &name); // classes without a target (color, text)
	Q_INVOKABLE void addFileSource(const QString &kindKey, const QString &fileUrl); // image | media, from a local file (path or file: URL)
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
	// Filters of the source behind an item, in application order (first = applied first). Filters belong to the source:
	// every scene that shows it gets them. Their settings use the same property editor.
	Q_INVOKABLE QVariantList filters(const QString &itemId);
	Q_INVOKABLE QVariantList filterTypes(const QString &itemId);
	Q_INVOKABLE void addFilter(const QString &itemId, const QString &typeId, const QString &name);
	Q_INVOKABLE void removeFilter(const QString &filterId);
	Q_INVOKABLE void moveFilter(const QString &filterId, int direction); // -1 = applied earlier, +1 = later
	Q_INVOKABLE void setFilterEnabled(const QString &filterId, bool on);
	Q_INVOKABLE void renameFilter(const QString &filterId, const QString &name);
	Q_INVOKABLE QVariantList filterProperties(const QString &filterId);
	Q_INVOKABLE void resetFilter(const QString &filterId);
	QString monitorDevice() const { return monitorId_; }
	Q_INVOKABLE QVariantList monitorDevices();
	Q_INVOKABLE void setMonitorDevice(const QString &id);
	Q_INVOKABLE void applyTrackPreset(const QString &preset); // mix | isolated
	Q_INVOKABLE void setFilterProperty(const QString &filterId, const QString &name, const QString &value);
	Q_INVOKABLE void setSourceProperty(const QString &itemId, const QString &name, const QString &value);
	// Devices the module lists now for a strip, as [{label, value}] ("default" first). Also refreshes the missing-device state.
	Q_INVOKABLE QVariantList audioDevices(const QString &key);
	Q_INVOKABLE void setAudioDevice(const QString &key, const QString &deviceId); // "" = off: nothing is captured
	Q_INVOKABLE void setAudioMuted(const QString &key, bool muted);
	Q_INVOKABLE void setAudioVolume(const QString &key, double db);
	Q_INVOKABLE void setAudioTracks(const QString &key, int mask); // bit i = mixed into recording track i+1 (1-63)
	Q_INVOKABLE void setAudioBalance(const QString &key, int percent); // -100 left .. 100 right
	Q_INVOKABLE void setAudioSync(const QString &key, int ms);
	Q_INVOKABLE void setAudioMonitor(const QString &key, const QString &mode); // off | only | both
	static constexpr const char *kMonitorNames[] = {"off", "only", "both"};
	Q_INVOKABLE void restartAudio(const QString &key); // manual retry: reopens the device
	Q_INVOKABLE void startRecording(); // records the on-air scene with recordingSettings
	Q_INVOKABLE void stopRecording(); // while finalizing and `stalled`, forces the file closed
	Q_INVOKABLE void setRecordingPaused(bool paused);
	Q_INVOKABLE void convertToMp4(const QList<QUrl> &files);
	Q_INVOKABLE void convertLastRecording();
	Q_INVOKABLE void cancelConversion(int id);
	Q_INVOKABLE void clearConversions(); // finished ones; the files stay
	Q_INVOKABLE QUrl recordingFolder() const { return QUrl::fromLocalFile(recSettings_["directory"].toString()); }
	// Projectors: a separate window showing the program (sceneId empty) or one scene, windowed or fullscreen (F11 / Esc in the
	// window). One window per target; opening it again brings it forward. Windows of a deleted scene close by themselves.
	Q_INVOKABLE void openProjector(const QString &sceneId, bool fullscreen = false);
	Q_INVOKABLE void closeProjectors();
	Q_PROPERTY(int projectorCount READ projectorCount NOTIFY projectorsChanged)
	int projectorCount() const { return int(projectors_.size()); }
	Q_INVOKABLE quint64 projectorDraws(const QString &sceneId) const; // frames drawn by that window's display (tests, diagnostics)
	Q_INVOKABLE void setGpuAdapter(int index);
	QVariantMap appearance() const { return appearance_; }
	Q_INVOKABLE void setAppearance(const QString &key, const QVariant &value);
	void readSystemAppearance(); // Windows high contrast / animation / transparency settings
	// producing | waiting (on air but no picture yet: target closed, device busy, game on another GPU) | inactive (not on air), or "" when the
	// item is not a capture source. Cheap; the Inspector asks once a second while a capture source is selected.
	Q_INVOKABLE QString captureStatus(const QString &itemId);
	QVariantList hotkeyActions() const { return hotkeyActions_; }
	QVariantMap hotkeys() const { return hotkeyState_; }
	Q_INVOKABLE void captureHotkey(const QString &action); // the next combination pressed in GetUp becomes its shortcut; Esc, a click or leaving GetUp cancels
	Q_INVOKABLE void clearHotkey(const QString &action);
	Q_INVOKABLE void setHotkeysEnabled(bool on); // off releases the keys and keeps the assignments
	Q_INVOKABLE void startVirtualCam();
	Q_INVOKABLE void stopVirtualCam();
	Q_INVOKABLE void startReplay();
	Q_INVOKABLE void saveReplay();
	Q_INVOKABLE void stopReplay();
	Q_INVOKABLE void refreshClips(); // looks again which files are still there
	Q_INVOKABLE void showClip(const QString &path); // opens its folder in Explorer with the file selected; only for a listed replay
	Q_INVOKABLE void playClip(const QString &path); // in the player Windows has for it; only for a listed replay
	Q_INVOKABLE void convertClip(const QString &path); // to MP4; only for a listed replay
	Q_INVOKABLE void removeClip(const QString &path); // from the list; never touches the file
	Q_INVOKABLE void openRecordingFolder();
	// key: picture | directory | filenameFormat | container | videoEncoder | audioEncoder | videoBitrate | audioBitrate | tracks | replaySeconds.
	// Refused while recording or buffering (the running output keeps its own settings). A vertical picture turns the vertical format on.
	Q_INVOKABLE void setRecordingSetting(const QString &key, const QVariant &value);
	// Every enabled destination, or none if one cannot start; withoutUnready: those that can. Deliberate: only ever called from the Go live button and its question.
	Q_INVOKABLE void startStreaming(bool withoutUnready = false);
	Q_INVOKABLE void limitStreams(int kbps); // no destination sends more video than this. Changes the settings: only on the user's word
	Q_INVOKABLE void stopStreaming();  // all of them
	Q_INVOKABLE void startDestination(const QString &id);
	Q_INVOKABLE void stopDestination(const QString &id);
	Q_INVOKABLE void addDestination(); // and selects it
	Q_INVOKABLE void removeDestination(const QString &id); // with its key; refused while it streams, and for the last one
	Q_INVOKABLE void selectDestination(const QString &id);
	Q_INVOKABLE void enableDestination(const QString &id, bool on);
	Q_INVOKABLE void setVideoSetting(const QString &key, const QVariant &value); // width | height | fps | size ("WxH")
	// Of the selected destination: name | service | server | key | picture (horizontal | vertical, which turns that format on) | ownBitrate (0: the one of all), refused while it streams. Of all: videoEncoder |
	// audioEncoder | videoBitrate | audioBitrate | delay | retries, refused while any does. uploadMbps (0: not known), at any time.
	Q_INVOKABLE void setStreamSetting(const QString &key, const QVariant &value);
	// The saved key, only when the user asks to see it. Until concealStreamKey, screen captures leave that window out.
	Q_INVOKABLE QString revealStreamKey(QObject *window);
	Q_INVOKABLE void concealStreamKey(QObject *window);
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
	// How the computer keeps up, for the status line, which asks once a second: {fps, targetFps, frameMs, budgetMs, cpu and ownCpu (percent of the whole
	// processor, all programs and GetUp, since the last call; -1 the first time), memoryMb (GetUp), freeGb (disk of the recordings, -1 not known), lost and frames
	// (since the first output that runs started; lost is -1 without any)}.
	Q_INVOKABLE QVariantMap stats();
	// Writes a text file for whoever helps with a problem: settings, last results and the logs, without keys, server paths or the user's Windows name.
	// Nothing is sent. Returns why it could not be saved, "" when it was.
	Q_INVOKABLE QString saveReport(const QUrl &file);
	// The setup of the first start (SetupWindow.qml). Pending until it is finished or skipped, also over restarts. finishSetup adds the captures
	// [{kind, value, label, corner}] to an empty scene, and puts each in its place when its size is known: filling the canvas, or small in the lower right corner.
	bool setupPending() const { return setupPending_; }
	Q_INVOKABLE void finishSetup(const QVariantList &captures);
	void setDataDir(const QString &dir) { dataDir_ = dir; } // before start(); default is the user's local app data
	QVariantMap savedLayout(); // before start(): Main.qml properties that open the window as it was left
	Q_INVOKABLE QVariantMap centredPlace(QSize size = {}) const; // {x, y, width, height} in the middle of the main screen; no size: the standard one
	Q_INVOKABLE void setLayout(const QVariantMap &l); // {x, y, width, height, maximized, leftWidth, rightWidth, rightTab, filesTab}, any of them
	void shutdown(); // final save, running files finished and the clean-exit marker; idempotent
	~StudioController() override;
	Q_INVOKABLE void undo();
	Q_INVOKABLE void redo();

signals:
	void stateChanged();
	void selectionChanged(); // also emitted by stateChanged's refresh; alone while a drag moves the item
	void recordingChanged();
	void replayChanged();
	void clipsChanged();
	void virtualCamChanged();
	void conversionsChanged();
	void gpuChanged();
	void appearanceChanged();
	void projectorsChanged();
	void hotkeyActionsChanged();
	void hotkeysChanged();
	void libraryChanged();
	void videoChanged();
	void noticeChanged();
	void savingChanged();
	void streamChanged();
	void streamSettingsChanged();
	void audioChanged();
	void audioKeysChanged();
	void audioLevelsChanged();

private:
	void report(const getup::obs::Status &s);
	void refresh();
	void cutTo(const getup::obs::Id &scene); // on air as soon as its captures have a picture, or kCutWaitMs later
	void finishCut(); // a cut that is still waiting happens now
	// Measured starts: 65 to 203 ms. shortcut: a scene whose window or game is not open waits all of it at every cut; remember those if it bothers.
	static constexpr int kCutWaitMs = 300;
	QTimer cutTimer_;
	QDeadlineTimer cutDeadline_;
	// preview editing (StudioPreviewEdit.cpp)
	struct Drag {
		bool active = false, moved = false;
		getup::obs::Id item;
		getup::obs::ItemTransform start;
		getup::Rect startBox;
		getup::Handle handle = getup::Handle::None; // None = move the item
		getup::Point startPoint;
		int cropW = 0, cropH = 0; // source size minus crop: what the scale multiplies
		getup::SnapTargets targets;
	} drag_;
	QVariantList propertyList(obs_source_t *source);
	getup::obs::Id shownScene() const { return editVertical_ ? getup::obs::verticalOf(editScene()) : editScene(); } // the same in the format being edited
	void showFormat(getup::obs::Format f);
	getup::obs::Id editScene() const; // what the lists, the inspector and the preview edit: Preview in Studio Mode, else Program (or the scene about to be)
	struct Screen {
		QPointer<PreviewHost> host;
		std::unique_ptr<getup::obs::Preview> display; // once it has been visible
	};
	void syncDisplays(); // bind the displays to the right scene (or the program) after any change
	void releaseVertical(); // no display looks at the vertical canvas until the next syncDisplays(): before it changes or goes
	void attachDisplay(PreviewHost *host, Screen &screen, bool edit, bool vertical);
	bool studioMode_ = false;
	bool editVertical_ = false;
	QTimer settleTimer_; // sources that wait for their first picture to get their place in the vertical format
	QVariantMap transition_;
	QVariantList transitionTypes_;
	void updateOverlay(const std::vector<getup::Guide> *guides = nullptr);
	std::vector<getup::Guide> guides_;
	void beginDrag(const getup::obs::ItemInfo &item, getup::Handle handle, getup::Point at);
	void applyDrag(getup::Point at, int modifiers);
	std::unique_ptr<getup::obs::ObsRuntime> runtime_;
	std::unique_ptr<getup::obs::Studio> studio_;
	std::unique_ptr<getup::obs::AudioMixer> mixer_;  // after the studio, before the runtime
	std::unique_ptr<getup::obs::Recorder> recorder_[2]; // [0] horizontal, [1] vertical. They finalize an active file before the studio and runtime go
	bool recUsed_[2] = {true, false}, recActive_[2] = {}; // by the last recording; at the last poll
	getup::obs::Status eachRecording(const std::function<getup::obs::Status(getup::obs::Recorder &)> &act);
	std::unique_ptr<getup::obs::ReplayBuffer> replayBuffer_; // same rule as recorder_
	std::unique_ptr<getup::obs::VirtualCam> virtualCam_; // same rule as recorder_
	std::unique_ptr<getup::obs::RemuxQueue> remux_; // cancels a running copy before the runtime goes
	struct Destination {
		QString id; // kept in the profile; its secrets are in the vault under it
		QString name, service, server, customServer, key;
		int ownKbps = 0; // video bitrate of its own; 0: the one of all
		bool enabled = true;
		bool test = false; // only with Twitch
		bool vertical = false; // the picture it gets
		QString problem;
		getup::obs::StreamProfileCheck profile;
		QVariantMap status;
		std::unique_ptr<getup::obs::Streamer> streamer;
	};
	const Destination *recordedStream(bool vertical) const;
	std::shared_ptr<const getup::obs::StreamConfig> recordingStream(bool vertical) const; // null: a quality of its own
	QString problemOf(const Destination &d) const; // why it cannot start, "" when it can
	bool plannedVertical_ = false; // whether the format was on when that was last looked at
	std::vector<Destination> destinations_; // never empty once started. Streams stop before the recorder, studio and runtime go
	size_t selectedDestination_ = 0;
	QStringList starting_; // asked to start and not yet told about
	QVariantList destinationList_;
	QVariantMap streamPlan_{{"count", 0}, {"kbps", 0}, {"share", 0.0}, {"fit", "unknown"}, {"uploadText", ""}, {"encodings", 0}, {"crowded", false}, {"encodingText", ""}, {"unready", QVariantList{}},
				{"oneKbps", 0}, {"fitKbps", 0}, {"recordText", ""}, {"recordAudioKbps", 0}, {"formatsText", ""}, {"loadText", ""}, {"skipped", 0}, {"overloaded", false},
				{"adviceText", ""}, {"adviceLow", false}, {"moreKbps", 0}, {"twitchText", ""}, {"twitchWorse", false}};
	getup::obs::ObsRuntime::Load loadBefore_; // when the first stream of now started
	getup::obs::ObsRuntime::Load statsBefore_; // when the first output of now started
	void startLog(bool crashed); // logs/session.txt; the one before becomes previous.txt, or crash.txt when it did not end normally
	void writeLog();
	QFile logFile_;
	size_t logSeen_ = 0;
	QTimer logTimer_;
	std::vector<std::string> failedLog_; // when the engine did not start
	void placeCaptures();
	bool setupPending_ = false;
	QTimer placeTimer_;
	QDeadlineTimer placeUntil_;
	QList<std::pair<QString, bool>> toPlace_; // {item, corner}
	quint64 cpuBefore_[3] = {};                // all, idle, GetUp: at the last stats()
	Destination &destination() { return destinations_[selectedDestination_]; }
	Destination *findDestination(const QString &id);
	Destination &newDestination(const QString &id);
	QStringList destinationNames() const;
	void publishDestinations();
	void publishStreamPlan();
	void startDestinations(const std::vector<Destination *> &go);
	std::vector<std::unique_ptr<Projector>> projectors_; // destroyed first: their displays go before studio_ and runtime_
	Screen edit_[2], air_[2]; // [0] horizontal, [1] vertical. Destroyed before recorder_, studio_ and runtime_ (declared after them)
	void pollRecording();
	void pollReplay();
	void loadClips(QStringList &notes);
	void saveClips();
	bool clipReady(const QString &path); // listed and still there; otherwise says why not
	QString clipsPath() const;
	void pollVirtualCam();
	void pollConversions();
	void convert(const std::vector<std::filesystem::path> &files);
	void pollStream();
	getup::obs::Status applyRecordingSetting(const QString &key, const QVariant &value); // validation + state, no report/emit
	getup::obs::Status applyVideo(const QVariantMap &next);
	getup::obs::Status applyVideoSetting(const QString &key, const QVariant &value);
	getup::obs::Status applyStreamSetting(const QString &key, const QVariant &value);
	// global shortcuts (StudioHotkeys.cpp)
	std::unique_ptr<GlobalHotkeys> hotkeys_;
	QMap<QString, GlobalHotkeys::Keys> hotkeyKeys_; // also of scenes in other collections
	bool hotkeysOn_ = true, hotkeysBlocked_ = false; // blocked: another program holds some of the keys
	QVariantList hotkeyActions_;
	QVariantMap hotkeyState_{{"enabled", true}, {"capturing", ""}, {"problemId", ""}, {"problem", ""}, {"rows", QVariantMap{}}};
	void loadHotkeys(const QJsonObject &saved);
	QJsonObject hotkeysDoc() const;
	void refreshHotkeys();
	void applyHotkeys();
	QString hotkeyConflict(const QString &action, GlobalHotkeys::Keys k) const;
	void hotkeyCaptured(int vk, int mods);
	void runHotkey(const QString &action);
	// persistence (StudioPersistence.cpp)
	void initPersistence();
	void markDirty();
	void resetProfileDefaults();
	QJsonObject profileDoc() const;
	QJsonObject collectionDoc() const;
	void applyProfile(const QString &id, QStringList &notes);
	bool applyCollection(const QString &id, QStringList &notes);
	void loadActive(QStringList &notes);
	void storeStreamSecrets();
	void forgetSecrets(const QString &destinationId);
	static QVariantMap idleStream();
	void setNotice(const QStringList &parts);
	void refreshLibraries();
	getup::storage::Library &lib(const QString &kind) { return kind == "profile" ? *profilesLib_ : *collectionsLib_; }
	getup::obs::StreamConfig streamConfig(const Destination &d, int mostKbps = 1000000) const;
	void publishStreamSettings();
	void pollAudio();                  // 30 Hz: levels; every 2 s also re-checks that chosen devices still exist
	void reportAudio(const getup::obs::Status &s); // message + republish, without rebuilding the scene lists
	void publishAudio();               // rebuild `audio` from the mixer
	QTimer audioTimer_;
	int sinceDeviceCheckMs_ = 0;
	QVariantMap audio_;
	QStringList audioKeys_;
	QVariantMap levels_;
	QString audioError_;
	QString monitorId_ = "default", monitorName_;
	QString audioKeyOf(const QString &ownerId) const; // "audio:<key>" owns the filters of a mixer input
	bool mixerFilter(const QString &filterId) const;
	QTimer recTimer_, replayTimer_, vcamTimer_, remuxTimer_, streamTimer_, saveTimer_;
	QString dataDir_, activeCollection_, activeProfile_, notice_;
	QVariantList collectionList_, profileList_;
	QVariantMap appearance_{{"theme", "system"}, {"highContrast", false}, {"reducedMotion", false}, {"reducedTransparency", false}, {"performance", false}, {"preview", true}, {"tiktokZones", false}, {"bothFormats", true}, {"textScale", "0"}, {"density", "normal"}, {"style", "solid"}, {"glass", "normal"}, {"systemTextScale", 100},
				{"systemHighContrast", false}, {"systemReducedMotion", false}, {"systemReducedTransparency", false}};
	QVariantMap gpu_{{"active", 0}, {"saved", 0}, {"activeName", ""}, {"choices", QVariantList{}}, {"restartNeeded", false}};
	QString startupNote_; // shown with the first notice (e.g. the saved GPU could not be used)
	bool applyAppearance(const QString &key, const QVariant &value); // false: unknown key or wrong value
	QString appDocPath() const;
	bool saveAppDoc(); // false: see `saving`, and the next save tries again
	bool appDirty_ = false;
	QVariantMap layout_, saving_{{"state", "off"}, {"error", ""}};
	void setSaving(const QString &state, const QString &error = {});
	QVariantMap videoSettings_{{"width", 1920}, {"height", 1080}, {"fps", "60"}};
	std::unique_ptr<getup::storage::Library> collectionsLib_, profilesLib_;
	std::unique_ptr<getup::storage::Vault> vault_;
	std::unique_ptr<QLockFile> instanceLock_; // one GetUp per data folder; a second one runs without saving
	bool loading_ = false, persistReady_ = false, shutDown_ = false;
	QVariantMap streaming_, streamSettings_;
	QStringList streamServices_;
	QVariantList streamServers_;
	QVariantMap vcam_{{"state", "idle"}, {"installed", false}, {"error", ""}};
	QVariantList conversions_, clips_;
	QVariantMap recording_, recSettings_, replay_{{"state", "idle"}};
	QVariantList videoEncoders_, audioEncoders_;
	// The on-air item with this id (and its source), or false. Selection and edits only ever address the on-air scene.
	bool findItem(const getup::obs::Id &id, getup::obs::ItemInfo &item, getup::obs::SourceInfo &source) const;

	QString engineError_, message_;
	QVariantList scenes_, items_, kinds_;
	QVariantMap selection_;
	getup::obs::Id selected_;
};
