#include "Storage.h"

#include "Uuid.h"

#include <QFileInfo>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>

#include <algorithm>

namespace getup::storage {

namespace {
constexpr qint64 kMaxDoc = 32 * 1024 * 1024; // a document is metadata, never media

bool readObject(const QString &path, QJsonObject &out, QString &why)
{
	QFile f(path);
	if (!f.open(QIODevice::ReadOnly)) {
		why = "cannot be opened";
		return false;
	}
	if (f.size() > kMaxDoc) {
		why = "is too large";
		return false;
	}
	QJsonParseError pe;
	const QJsonDocument d = QJsonDocument::fromJson(f.readAll(), &pe);
	if (pe.error != QJsonParseError::NoError || !d.isObject()) {
		why = "is not valid JSON";
		return false;
	}
	out = d.object();
	return true;
}
} // namespace

bool isUuid(const QString &s)
{
	static const QRegularExpression re("^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$");
	return re.match(s).hasMatch();
}

LoadResult loadJson(const QString &path)
{
	LoadResult r;
	if (!QFile::exists(path) && !QFile::exists(path + ".bak")) {
		r.missing = true;
		return r;
	}
	QString why;
	if (QFile::exists(path) && readObject(path, r.doc, why)) {
		if (r.doc.value("schemaVersion").toInt(0) > kSchemaVersion) {
			r.doc = {};
			r.note = QString("%1 was written by a newer GetUp and was not opened.").arg(QFileInfo(path).fileName());
			return r;
		}
		r.ok = true;
		return r;
	}
	const QString firstProblem = QFile::exists(path) ? why : "is missing";
	if (QFile::exists(path)) { // keep the evidence; never delete a file we could not read
		QFile::remove(path + ".corrupt");
		QFile::rename(path, path + ".corrupt");
	}
	if (readObject(path + ".bak", r.doc, why)) {
		r.ok = true;
		r.note = QString("%1 %2; the last good copy was restored.").arg(QFileInfo(path).fileName(), firstProblem);
		return r;
	}
	r.note = QString("%1 %2 and there is no usable backup; it was set aside as .corrupt.").arg(QFileInfo(path).fileName(), firstProblem);
	return r;
}

bool saveJson(const QString &path, const QJsonObject &doc, QString *error)
{
	auto fail = [&](const QString &why) { if (error) *error = why; return false; };
	if (!QDir().mkpath(QFileInfo(path).absolutePath()))
		return fail("The folder for the settings could not be created.");
	QJsonObject withVersion = doc;
	withVersion["schemaVersion"] = kSchemaVersion;
	const QByteArray bytes = QJsonDocument(withVersion).toJson(QJsonDocument::Indented);
	QJsonObject current;
	QString why;
	if (QFile::exists(path) && readObject(path, current, why)) { // only a readable file becomes the new last-good copy
		QFile::remove(path + ".bak");
		QFile::copy(path, path + ".bak");
	}
	QSaveFile f(path);
	if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size() || !f.commit())
		return fail("The settings could not be written (is the disk full or the folder read-only?).");
	return true;
}

// ---- Library --------------------------------------------------------------------------------

QString Library::pathFor(const QString &id) const { return isUuid(id) ? QDir(dir_).filePath(id + ".json") : QString(); }

QString Library::validateName(const QString &name, const QString &exceptId) const
{
	const QString n = name.trimmed();
	if (n.isEmpty())
		return "Enter a name.";
	if (n.size() > 80)
		return "The name can have at most 80 characters.";
	for (const QChar c : n)
		if (c.unicode() < 0x20)
			return "The name cannot contain control characters.";
	for (const Entry &e : list())
		if (e.id != exceptId && e.name.compare(n, Qt::CaseInsensitive) == 0)
			return "That name is already used.";
	return {};
}

QString Library::uniqueName(const QString &wanted) const
{
	const QString base = wanted.trimmed().left(70);
	QString n = base;
	for (int i = 2; !validateName(n).isEmpty() && i < 1000; ++i)
		n = QString("%1 (%2)").arg(base).arg(i);
	return n;
}

QList<Library::Entry> Library::list() const
{
	QList<Entry> out;
	for (const QFileInfo &fi : QDir(dir_).entryInfoList({"*.json"}, QDir::Files)) {
		if (!isUuid(fi.completeBaseName()))
			continue;
		QJsonObject o;
		QString why;
		if (readObject(fi.absoluteFilePath(), o, why) && o.value("kind").toString() == kind_)
			out.push_back({fi.completeBaseName(), o.value("name").toString()});
	}
	std::sort(out.begin(), out.end(), [](const Entry &a, const Entry &b) { return a.name.compare(b.name, Qt::CaseInsensitive) < 0; });
	return out;
}

LoadResult Library::load(const QString &id) const
{
	const QString p = pathFor(id);
	if (p.isEmpty()) {
		LoadResult r;
		r.note = "Unknown document.";
		return r;
	}
	LoadResult r = loadJson(p);
	if (r.ok && r.doc.value("kind").toString() != kind_) {
		r.ok = false;
		r.doc = {};
		r.note = "That document is not a " + kind_ + ".";
	}
	return r;
}

bool Library::save(const QString &id, QJsonObject doc, QString *error) const
{
	const QString p = pathFor(id);
	if (p.isEmpty()) {
		if (error) *error = "Unknown document.";
		return false;
	}
	doc["kind"] = kind_;
	if (!doc.contains("name")) { // a caller saving only the body keeps the stored name
		QJsonObject cur;
		QString why;
		if (!readObject(p, cur, why) || cur.value("name").toString().isEmpty()) {
			if (error) *error = "The file to save to is missing or cannot be read.";
			return false;
		}
		doc["name"] = cur.value("name");
	}
	return saveJson(p, doc, error);
}

QString Library::create(const QString &name, const QJsonObject &body, QString *error)
{
	if (const QString why = validateName(name); !why.isEmpty()) {
		if (error) *error = why;
		return {};
	}
	const QString id = QString::fromStdString(getup::newUuid());
	QJsonObject doc = body;
	doc["name"] = name.trimmed();
	return save(id, doc, error) ? id : QString();
}

QString Library::duplicate(const QString &id, const QString &name, QString *error)
{
	const LoadResult r = load(id);
	if (!r.ok) {
		if (error) *error = r.note.isEmpty() ? "Unknown document." : r.note;
		return {};
	}
	return create(name, r.doc, error);
}

bool Library::rename(const QString &id, const QString &name, QString *error)
{
	if (const QString why = validateName(name, id); !why.isEmpty()) {
		if (error) *error = why;
		return false;
	}
	LoadResult r = load(id);
	if (!r.ok) {
		if (error) *error = r.note.isEmpty() ? "Unknown document." : r.note;
		return false;
	}
	r.doc["name"] = name.trimmed();
	return save(id, r.doc, error);
}

bool Library::remove(const QString &id, QString *error)
{
	const QString p = pathFor(id);
	if (p.isEmpty() || !QFile::exists(p)) {
		if (error) *error = "Unknown document.";
		return false;
	}
	QFile::remove(p + ".bak");
	if (!QFile::remove(p)) {
		if (error) *error = "The file could not be deleted.";
		return false;
	}
	return true;
}

bool Library::exportTo(const QString &id, const QString &path, QString *error) const
{
	const LoadResult r = load(id);
	if (!r.ok) {
		if (error) *error = r.note.isEmpty() ? "Unknown document." : r.note;
		return false;
	}
	if (QFileInfo(path).isRelative() || path.isEmpty()) {
		if (error) *error = "Choose a full file path.";
		return false;
	}
	return saveJson(path, r.doc, error);
}

QString Library::importFrom(const QString &path, QString *error)
{
	QJsonObject o;
	QString why;
	if (!readObject(path, o, why)) {
		if (error) *error = QString("The file %1.").arg(why);
		return {};
	}
	if (o.value("kind").toString() != kind_) {
		if (error) *error = "That file is not a " + kind_ + " exported by GetUp.";
		return {};
	}
	if (o.value("schemaVersion").toInt(0) < 1 || o.value("schemaVersion").toInt(0) > kSchemaVersion) {
		if (error) *error = "That file was written by a different GetUp version.";
		return {};
	}
	return create(uniqueName(o.value("name").toString("Imported")), o, error);
}

} // namespace getup::storage
