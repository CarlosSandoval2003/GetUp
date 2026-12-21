#pragma once
#include <QJsonObject>
#include <QList>
#include <QString>

namespace getup::storage {

inline constexpr int kSchemaVersion = 1;

// One JSON document on disk. Saves are atomic (QSaveFile) and keep the previous good file as `<path>.bak`.
// Loads fall back to that backup when the file is unreadable or not a JSON object; the broken file is kept as `<path>.corrupt`.
struct LoadResult {
	bool ok = false;     // false: neither the file nor its backup could be read (or the file does not exist)
	bool missing = false; // nothing on disk, not an error
	QString note;        // user-facing sentence when something was recovered or refused
	QJsonObject doc;
};
LoadResult loadJson(const QString &path);
bool saveJson(const QString &path, const QJsonObject &doc, QString *error = nullptr);

// Named documents (scene collections, profiles) as `<dir>/<uuid>.json`. A document is {schemaVersion, kind, name, ...}.
// The id is the file name; it never comes from the user, so a name or an imported file cannot escape the folder.
class Library {
public:
	struct Entry {
		QString id, name;
	};
	Library(QString dir, QString kind) : dir_(std::move(dir)), kind_(std::move(kind)) {}

	QList<Entry> list() const; // sorted by name
	LoadResult load(const QString &id) const;
	bool save(const QString &id, QJsonObject doc, QString *error = nullptr) const; // keeps kind/name/schemaVersion in the document
	QString create(const QString &name, const QJsonObject &body, QString *error = nullptr); // "" on failure
	QString duplicate(const QString &id, const QString &name, QString *error = nullptr);
	bool rename(const QString &id, const QString &name, QString *error = nullptr);
	bool remove(const QString &id, QString *error = nullptr);
	bool exportTo(const QString &id, const QString &path, QString *error = nullptr) const;
	QString importFrom(const QString &path, QString *error = nullptr); // new id; a clashing name gets " (2)"
	QString uniqueName(const QString &wanted) const;
	QString validateName(const QString &name, const QString &exceptId = {}) const; // "" when fine, else the reason

private:
	QString pathFor(const QString &id) const;
	QString dir_, kind_;
};

bool isUuid(const QString &s);

} // namespace getup::storage
