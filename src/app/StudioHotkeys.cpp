// Global shortcuts of StudioController: which commands can have one, the conflict rules, and running them. Bindings are GetUp-wide
// (config/app.json) and never part of an exported collection or profile: importing a file must not take keys from other programs.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "StudioController.h"

#include <QJsonObject>

using Keys = GlobalHotkeys::Keys;

void StudioController::loadHotkeys(const QJsonObject &saved)
{
	hotkeysOn_ = saved.value("enabled").toBool(true);
	const QJsonObject keys = saved.value("keys").toObject();
	for (auto it = keys.begin(); it != keys.end(); ++it) // applyHotkeys() judges them; an unusable one stays listed with its reason
		hotkeyKeys_[it.key()] = {it->toObject().value("key").toInt(), it->toObject().value("modifiers").toInt()};
}

// shortcut: the shortcut of a deleted scene stays in this file (an undo brings its id back), prune when the file is ever noticeably large.
QJsonObject StudioController::hotkeysDoc() const
{
	QJsonObject keys;
	for (auto it = hotkeyKeys_.begin(); it != hotkeyKeys_.end(); ++it)
		keys[it.key()] = QJsonObject{{"key", it->vk}, {"modifiers", it->mods}};
	return {{"enabled", hotkeysOn_}, {"keys", keys}};
}

// Follows the scene list; does nothing while that stays the same.
void StudioController::refreshHotkeys()
{
	if (!hotkeys_)
		return;
	QVariantList now;
	auto add = [&](const char *group, const QString &id, const QString &label) { now.append(QVariantMap{{"id", id}, {"label", label}, {"group", group}}); };
	add("Recording", "record.start", "Start recording");
	add("Recording", "record.stop", "Stop recording");
	add("Recording", "record.pause", "Pause or resume recording");
	add("Recording", "replay.save", "Save replay");
	for (const QString &key : audioKeys_)
		add("Mute or unmute", "mute:" + key, audio_[key].toMap()["label"].toString());
	for (const QVariant &s : scenes_)
		add("Switch to scene", "scene:" + s.toMap()["id"].toString(), s.toMap()["name"].toString());
	if (now == hotkeyActions_)
		return;
	hotkeyActions_ = now;
	emit hotkeyActionsChanged();
	applyHotkeys();
}

// Why `action` may not have these keys because of GetUp itself; empty when it may.
QString StudioController::hotkeyConflict(const QString &action, Keys k) const
{
	// The Ctrl+Shift shortcuts of Main.qml. While a global one is on, the window never sees its keys, so only the same command may share them.
	static constexpr struct { int vk; const char *action, *what; } window[] = {
		{'P', "record.pause", "pause the recording"}, {'S', "replay.save", "save a replay"}, {'R', "", "start and stop recording"}, {'Z', "", "redo"}};
	for (const auto &w : window)
		if (k == Keys{w.vk, MOD_CONTROL | MOD_SHIFT} && action != w.action)
			return QString("%1 is what you press inside GetUp to %2. Choose another combination.").arg(GlobalHotkeys::name(k), w.what);
	for (const QVariant &v : hotkeyActions_)
		if (const QVariantMap a = v.toMap(); a["id"] != action && hotkeyKeys_.value(a["id"].toString()) == k)
			return QString("%1 is already used for \"%2\" (%3).").arg(GlobalHotkeys::name(k), a["label"].toString(), a["group"].toString().toLower());
	return {};
}

void StudioController::applyHotkeys()
{
	if (!hotkeys_)
		return;
	QMap<QString, Keys> wanted;
	QVariantMap rows;
	for (const QVariant &v : hotkeyActions_) {
		const QString id = v.toMap()["id"].toString();
		const auto it = hotkeyKeys_.constFind(id);
		if (it == hotkeyKeys_.constEnd())
			continue;
		QString note = GlobalHotkeys::refusal(*it);
		if (note.isEmpty() && !wanted.key(*it).isNull()) // two collections can use the same keys until a shared command takes them
			note = "Not active: another command here has the same keys.";
		if (note.isEmpty())
			wanted[id] = *it;
		rows[id] = QVariantMap{{"keys", GlobalHotkeys::name(*it)}, {"note", note}};
	}
	hotkeysBlocked_ = false;
	for (const QString &id : hotkeys_->set(hotkeysOn_ ? wanted : QMap<QString, Keys>{})) {
		QVariantMap row = rows[id].toMap();
		row["note"] = "Not active: another program already uses these keys. Close it or choose others.";
		rows[id] = row;
		hotkeysBlocked_ = true;
	}
	hotkeyState_["capturing"] = QString(); // registering ends a capture, whoever asked for it
	hotkeyState_["enabled"] = hotkeysOn_;
	hotkeyState_["rows"] = rows;
	emit hotkeysChanged();
}

void StudioController::setHotkeysEnabled(bool on)
{
	hotkeysOn_ = on;
	if (persistReady_ && !shutDown_)
		saveAppDoc();
	applyHotkeys();
}

void StudioController::captureHotkey(const QString &action)
{
	if (!hotkeys_)
		return;
	hotkeyState_["capturing"] = action;
	hotkeyState_["problemId"] = hotkeyState_["problem"] = QString();
	hotkeys_->startCapture();
	emit hotkeysChanged();
}

void StudioController::hotkeyCaptured(int vk, int mods)
{
	const QString action = hotkeyState_["capturing"].toString();
	const Keys k{vk, mods};
	if (vk != 0) {
		QString problem = GlobalHotkeys::refusal(k);
		if (problem.isEmpty())
			problem = hotkeyConflict(action, k);
		if (problem.isEmpty()) {
			hotkeyKeys_[action] = k;
			if (persistReady_ && !shutDown_)
				saveAppDoc();
		} else {
			hotkeyState_["problemId"] = action;
			hotkeyState_["problem"] = problem;
		}
	}
	applyHotkeys(); // also after a cancel: capturing took every registration away
}

void StudioController::clearHotkey(const QString &action)
{
	hotkeyKeys_.remove(action);
	hotkeyState_["problemId"] = hotkeyState_["problem"] = QString();
	if (persistReady_ && !shutDown_)
		saveAppDoc();
	applyHotkeys();
}

void StudioController::runHotkey(const QString &action)
{
	if (!hotkeys_) // a press that was still queued when GetUp began to close
		return;
	const QString rec = recording_["state"].toString(), arg = action.section(':', 1);
	if (action == "record.start") {
		if (rec == "idle")
			startRecording();
	} else if (action == "record.stop") {
		if (rec != "idle" && rec != "stopping") // never forces a file closed: that is a decision for the button
			stopRecording();
	} else if (action == "record.pause") {
		if (rec == "recording" || rec == "paused")
			setRecordingPaused(rec == "recording");
	} else if (action == "replay.save") {
		saveReplay();
	} else if (action.startsWith("mute:")) {
		if (const QVariantMap strip = audio_[arg].toMap(); strip["state"].toString() != "off")
			setAudioMuted(arg, !strip["muted"].toBool());
	} else if (action.startsWith("scene:")) {
		selectScene(arg); // like a click on it: in Studio Mode it goes to Preview
	}
}
