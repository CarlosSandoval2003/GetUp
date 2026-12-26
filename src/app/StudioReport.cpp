#include "Redact.h"
#include "StudioController.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSysInfo>

#include <algorithm>

using namespace getup::obs;

// The log of the engine on disk, and the report that a user saves to ask for help (PLAN 9.2, P07-04).

namespace {

// Keys never get into the log (Redact.h). This also takes out who uses the computer, in a text that is going to be shared.
QString forSharing(const QString &text)
{
	QStringList lines = text.split('\n');
	for (QString &l : lines) // one at a time: a "key:" at the end of one has nothing to do with the next
		l = QString::fromStdString(getup::redactSecrets(l.toStdString()));
	QString out = lines.join('\n');
	const QString home = QDir::homePath(), native = QDir::toNativeSeparators(home);
	for (const QString &form : {home, native, QString(native).replace("\\", "\\\\")}) // the last one as JSON writes it
		out.replace(form, "%USERPROFILE%", Qt::CaseInsensitive);
	for (const auto &[name, instead] : {std::pair{qEnvironmentVariable("USERNAME"), "<user>"}, {QDir::home().dirName(), "<user>"}, {qEnvironmentVariable("COMPUTERNAME"), "<computer>"}})
		if (name.size() > 2) // a shorter one would garble ordinary words
			out.replace(QRegularExpression("\\b" + QRegularExpression::escape(name) + "\\b", QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption), instead);
	return out;
}

QString json(const QVariantMap &m) { return QString::fromUtf8(QJsonDocument::fromVariant(m).toJson()); }

} // namespace

void StudioController::startLog(bool crashed)
{
	const QDir dir(QDir(dataDir_).filePath("logs"));
	dir.mkpath(".");
	const QString now = dir.filePath("session.txt"), before = dir.filePath(crashed ? "crash.txt" : "previous.txt");
	if (QFile::exists(now)) {
		QFile::remove(before);
		QFile::rename(now, before);
	}
	logFile_.setFileName(now);
	if (!logFile_.open(QIODevice::WriteOnly)) // GetUp works without it
		return;
	writeLog();
	logTimer_.callOnTimeout(this, &StudioController::writeLog);
	logTimer_.start(2000); // the engine's own threads never wait for the disk; a crash loses this much
}

void StudioController::writeLog()
{
	if (!runtime_ || !logFile_.isOpen() || logFile_.size() > 2 << 20) // shortcut: stops at 2 MB, start a second file when a real session gets there
		return;
	for (const std::string &line : runtime_->logLines(&logSeen_))
		logFile_.write((line + "\n").c_str());
	logFile_.flush();
}

QString StudioController::saveReport(const QUrl &file)
{
	QString text = "GetUp report, " + QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm") +
		       "\n\nYou asked GetUp for this file, and GetUp has not sent it to anyone.\n"
		       "Stream keys, server paths and your Windows user name are taken out. The names of your sources, devices, programs and files are in it:\n"
		       "read it before you share it.\n";
	auto part = [&](const QString &title, const QString &body) { text += "\n\n== " + title + " ==\n" + body; };
	part("Program", QString("GetUp %1, Qt %2, %3 (%4)\n").arg(QCoreApplication::applicationVersion(), qVersion(), QSysInfo::prettyProductName(), QSysInfo::kernelVersion()));
	if (!engineError_.isEmpty())
		part("The engine did not start", engineError_ + "\n");
	part("Now", json({{"notice", notice_}, {"message", message_}, {"load", stats()}, {"recording", recording_}, {"replay", replay_}, {"streams", destinationList_}, {"virtualCamera", vcam_}, {"graphics", gpu_}}));
	part("Settings", json({{"video", videoSettings_}, {"recording", recSettings_}, {"stream", streamSettings_}, {"appearance", appearance_}, {"audio", audio_}}));
	QString scenes; // by scene: the sources that only Undo still holds would mislead
	if (studio_) {
		const std::vector<SourceInfo> all = studio_->sources();
		for (const SceneInfo &scene : studio_->scenes()) {
			scenes += QString::fromStdString(scene.name) + (scene.id == studio_->programScene() ? " (on air)\n" : "\n");
			for (const ItemInfo &i : scene.items)
				if (const auto s = std::ranges::find(all, i.sourceId, &SourceInfo::id); s != all.end())
					scenes += QString("  %1 (%2), %3%4\n").arg(QString::fromStdString(s->name), QString::fromStdString(s->typeId), s->width ? QString("%1x%2").arg(s->width).arg(s->height) : QString("no picture"), i.visible ? "" : ", hidden");
		}
	}
	part("Scenes and their sources", scenes);
	QString log;
	for (const std::string &line : runtime_ ? runtime_->logLines() : failedLog_)
		log += QString::fromStdString(line) + "\n";
	part("Log of this session", log);
	for (const auto &[name, title] : {std::pair{"previous.txt", "Log of the session before"}, {"crash.txt", "Log of the last session that did not end normally"}})
		if (QFile f(QDir(dataDir_).filePath(QString("logs/") + name)); f.open(QIODevice::ReadOnly))
			part(title + QString(", ") + QFileInfo(f).lastModified().toString("yyyy-MM-dd HH:mm"), QString::fromUtf8(f.readAll()));

	const QByteArray out = forSharing(text).toUtf8();
	QSaveFile to(file.toLocalFile());
	if (to.open(QIODevice::WriteOnly) && to.write(out) == out.size() && to.commit())
		return {};
	return "The report could not be saved: " + to.errorString();
}
