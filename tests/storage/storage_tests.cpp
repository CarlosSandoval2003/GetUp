// E4: atomic JSON documents with backup recovery, named-document library, DPAPI vault. Real files in a temp folder.
#include "Storage.h"
#include "Vault.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>

#include <cstdio>

using namespace getup::storage;

namespace {
int g_failed = 0;
void check(bool ok, const char *what)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
	g_failed += !ok;
}
bool writeRaw(const QString &path, const QByteArray &b)
{
	QFile f(path);
	return f.open(QIODevice::WriteOnly | QIODevice::Truncate) && f.write(b) == b.size();
}
QByteArray readRaw(const QString &path)
{
	QFile f(path);
	return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}
} // namespace

int main(int argc, char **argv)
{
	QCoreApplication app(argc, argv);
	QTemporaryDir tmp;
	const QString root = tmp.path();

	// ---- atomic JSON with backup ----
	const QString f = root + "/a/doc.json";
	check(loadJson(f).missing, "a file that does not exist is 'missing', not an error");
	QString err;
	check(saveJson(f, {{"v", 1}}, &err) && !QFile::exists(f + ".bak"), "first save writes the file, no backup yet");
	check(saveJson(f, {{"v", 2}}) && QFile::exists(f + ".bak") && loadJson(f + ".bak").doc.value("v").toInt() == 1, "second save keeps the previous file as .bak");
	LoadResult r = loadJson(f);
	check(r.ok && r.doc.value("v").toInt() == 2 && r.doc.value("schemaVersion").toInt() == kSchemaVersion && r.note.isEmpty(), "load returns the latest, stamped with the schema version");
	writeRaw(f, "{ this is not json");
	r = loadJson(f);
	check(r.ok && r.doc.value("v").toInt() == 1 && r.note.contains("last good copy"), "corrupt file: restored from the backup and explained");
	check(QFile::exists(f + ".corrupt") && readRaw(f + ".corrupt") == "{ this is not json", "the corrupt file is kept as evidence");
	check(!QFile::exists(f), "after recovery the next save rewrites the file");
	writeRaw(f, "garbage");
	writeRaw(f + ".bak", "also garbage");
	r = loadJson(f);
	check(!r.ok && !r.missing && r.note.contains("no usable backup"), "corrupt file and corrupt backup: reported, nothing invented");
	writeRaw(f, QJsonDocument(QJsonObject{{"schemaVersion", kSchemaVersion + 1}}).toJson());
	r = loadJson(f);
	check(!r.ok && r.note.contains("newer GetUp"), "a newer schema is refused, not guessed");
	writeRaw(root + "/arr.json", "[1,2,3]");
	check(!loadJson(root + "/arr.json").ok, "a JSON array is not a document");

	// ---- named documents ----
	Library lib(root + "/collections", "collection");
	QString id1 = lib.create("Zeta", {{"x", 1}}, &err), id2 = lib.create("alpha", {{"x", 2}}, &err);
	check(!id1.isEmpty() && !id2.isEmpty() && isUuid(id1), "documents get uuid ids");
	check(lib.list().size() == 2 && lib.list().first().name == "alpha", "list is sorted by name, case-insensitive");
	check(lib.create("ALPHA", {}, &err).isEmpty() && err.contains("already used"), "duplicate name (any case) refused");
	check(lib.create("   ", {}, &err).isEmpty() && lib.create(QString(81, 'a'), {}, &err).isEmpty() && lib.create("a\nb", {}, &err).isEmpty(), "empty, long and control-character names refused");
	check(lib.load("../../etc/passwd").note == "Unknown document." && !lib.remove("..\\x") && !lib.exportTo("not-a-uuid", root + "/e.json"), "an id that is not a uuid never reaches the file system");
	const QString dup = lib.duplicate(id1, "Zeta copy", &err);
	check(!dup.isEmpty() && lib.load(dup).doc.value("x").toInt() == 1 && lib.load(dup).doc.value("name").toString() == "Zeta copy", "duplicate copies the content under a new name");
	check(lib.rename(dup, "Zeta 2") && lib.load(dup).doc.value("name").toString() == "Zeta 2", "rename");
	check(!lib.rename(dup, "alpha", &err) && lib.rename(dup, "Zeta 2"), "rename to a used name refused; to its own name is fine");
	check(lib.remove(dup) && !QFile::exists(root + "/collections/" + dup + ".json") && lib.list().size() == 2, "remove deletes the file");
	check(!lib.remove(dup), "removing twice says unknown");
	const QString exported = root + "/out/alpha.json";
	check(lib.exportTo(id2, exported, &err) && QFile::exists(exported), "export writes a self-contained file");
	const QString imported = lib.importFrom(exported, &err);
	check(!imported.isEmpty() && imported != id2 && lib.load(imported).doc.value("name").toString() == "alpha (2)" && lib.load(imported).doc.value("x").toInt() == 2, "import gets a new id and a free name");
	Library profiles(root + "/profiles", "profile");
	check(profiles.importFrom(exported, &err).isEmpty() && err.contains("not a profile"), "a file of another kind is refused");
	writeRaw(root + "/bad.json", "nope");
	check(lib.importFrom(root + "/bad.json", &err).isEmpty() && lib.importFrom(root + "/missing.json", &err).isEmpty(), "unreadable files are refused");
	writeRaw(root + "/v9.json", QJsonDocument(QJsonObject{{"kind", "collection"}, {"name", "n"}, {"schemaVersion", 9}}).toJson());
	check(lib.importFrom(root + "/v9.json", &err).isEmpty() && err.contains("different GetUp"), "a file from another schema version is refused");
	writeRaw(root + "/collections/not-a-uuid.json", "{}");
	check(lib.list().size() == 3, "stray files in the folder are ignored");

	// ---- vault ----
	Vault vault(root + "/vault");
	const QByteArray secret = "SENTINEL-stream-key-0123456789";
	check(!vault.contains("k1") && !vault.load("k1").has_value(), "nothing stored yet");
	check(vault.store("k1", secret, &err) && vault.contains("k1"), "store");
	const auto back = vault.load("k1", &err);
	check(back && *back == secret, "load returns the secret for the same Windows user");
	const QByteArray onDisk = readRaw(root + "/vault/k1.bin");
	check(!onDisk.isEmpty() && !onDisk.contains("SENTINEL") && !onDisk.contains("stream-key"), "the blob on disk is not plaintext");
	check(!vault.store("../evil", secret) && !vault.store("a/b", secret) && !vault.store("", secret) && !vault.load("..\\x").has_value(), "invalid refs refused");
	check(vault.store("k1", "other-secret") && *vault.load("k1") == "other-secret", "store replaces");
	QByteArray tampered = readRaw(root + "/vault/k1.bin");
	tampered[tampered.size() / 2] = char(tampered[tampered.size() / 2] ^ 0x55);
	writeRaw(root + "/vault/k1.bin", tampered);
	check(!vault.load("k1", &err).has_value() && err.contains("Enter it again"), "a damaged blob fails cleanly and asks for re-entry");
	check(vault.remove("k1") && !vault.contains("k1") && vault.remove("k1"), "remove (idempotent)");
	for (const char *ref : {"stream-p1", "stream-p1-d2", "server-p1-d2", "stream-p2"})
		vault.store(ref, secret);
	QStringList of = vault.refsOf("p1");
	of.sort();
	check(of == QStringList{"server-p1-d2", "stream-p1", "stream-p1-d2"} && vault.refsOf("*").isEmpty() && vault.refsOf("").isEmpty(), "every secret of a profile is found, and only those");

	// ---- the secret never reached any file of the folder ----
	bool leak = false;
	for (QDirIterator it(root, QDir::Files, QDirIterator::Subdirectories); it.hasNext();)
		leak |= readRaw(it.next()).contains("SENTINEL");
	check(!leak, "no file under the data folder contains the secret in plaintext");

	// ---- a save that cannot happen says so and destroys nothing ----
	{
		check(writeRaw(root + "/blocker", "plain file"), "fixture: a plain file");
		QString why;
		check(!saveJson(root + "/blocker/x.json", {{"v", 1}}, &why) && !why.isEmpty(), "saving below a plain file fails with a reason");
		QDir().mkpath(root + "/asdir.json");
		check(writeRaw(root + "/asdir.json/keep.txt", "keep"), "fixture: a folder where the document should be");
		why.clear();
		check(!saveJson(root + "/asdir.json", {{"v", 1}}, &why) && !why.isEmpty() && readRaw(root + "/asdir.json/keep.txt") == "keep", "saving over a folder fails and leaves it intact");
		const QString good = root + "/keepme.json";
		check(saveJson(good, {{"v", 1}}) && saveJson(good, {{"v", 2}}), "fixture: a document with a backup");
		const QByteArray before = readRaw(good);
		QFile lockedOpen(good); // an open handle without share-delete: the atomic rename cannot replace it
		check(lockedOpen.open(QIODevice::ReadOnly), "fixture: file held open by another reader");
		why.clear();
		const bool saved = saveJson(good, {{"v", 3}}, &why);
		lockedOpen.close();
		check(saved || (!why.isEmpty() && readRaw(good) == before), "a save blocked by an open handle either succeeds or leaves the old document whole");
		check(loadJson(good).ok, "the document is readable afterwards");
	}

	std::printf(g_failed ? "storage_tests: %d FAILED\n" : "storage_tests: all passed\n", g_failed);
	return g_failed ? 1 : 0;
}
