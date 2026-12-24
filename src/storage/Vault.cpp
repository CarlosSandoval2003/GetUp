#include "Vault.h"

#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QSaveFile>

#include <windows.h>
#include <wincrypt.h>

namespace getup::storage {

namespace {
const char kEntropy[] = "GetUp vault v1"; // binds the blob to this use; DPAPI already binds it to the Windows user
DATA_BLOB blobOf(const QByteArray &b) { return {static_cast<DWORD>(b.size()), reinterpret_cast<BYTE *>(const_cast<char *>(b.constData()))}; }
} // namespace

QString Vault::pathFor(const QString &ref) const
{
	static const QRegularExpression ok("^[A-Za-z0-9-]{1,64}$");
	return ok.match(ref).hasMatch() ? QDir(dir_).filePath(ref + ".bin") : QString();
}

QStringList Vault::refsOf(const QString &id) const
{
	if (pathFor(id).isEmpty())
		return {};
	QStringList refs = QDir(dir_).entryList({"*-" + id + "*.bin"}, QDir::Files);
	for (QString &r : refs)
		r.chop(4);
	return refs;
}
bool Vault::contains(const QString &ref) const { return !pathFor(ref).isEmpty() && QFile::exists(pathFor(ref)); }

bool Vault::store(const QString &ref, const QByteArray &secret, QString *error) const
{
	auto fail = [&](const QString &why) { if (error) *error = why; return false; };
	const QString path = pathFor(ref);
	if (path.isEmpty())
		return fail("Invalid credential reference.");
	QByteArray entropy(kEntropy), plain = secret;
	DATA_BLOB in = blobOf(plain), ent = blobOf(entropy), out{};
	if (!CryptProtectData(&in, L"GetUp", &ent, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out))
		return fail("Windows could not protect the secret for this user.");
	const QByteArray blob(reinterpret_cast<const char *>(out.pbData), static_cast<qsizetype>(out.cbData));
	LocalFree(out.pbData);
	SecureZeroMemory(plain.data(), static_cast<SIZE_T>(plain.size()));
	if (!QDir().mkpath(dir_))
		return fail("The credential folder could not be created.");
	QSaveFile f(path);
	if (!f.open(QIODevice::WriteOnly) || f.write(blob) != blob.size() || !f.commit())
		return fail("The credential could not be written.");
	return true;
}

std::optional<QByteArray> Vault::load(const QString &ref, QString *error) const
{
	const QString path = pathFor(ref);
	QFile f(path);
	if (path.isEmpty() || !f.open(QIODevice::ReadOnly))
		return std::nullopt;
	QByteArray blob = f.readAll(), entropy(kEntropy);
	DATA_BLOB in = blobOf(blob), ent = blobOf(entropy), out{};
	if (!CryptUnprotectData(&in, nullptr, &ent, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) {
		if (error)
			*error = "The saved credential cannot be read by this Windows user. Enter it again.";
		return std::nullopt;
	}
	QByteArray secret(reinterpret_cast<const char *>(out.pbData), static_cast<qsizetype>(out.cbData));
	SecureZeroMemory(out.pbData, out.cbData);
	LocalFree(out.pbData);
	return secret;
}

bool Vault::remove(const QString &ref) const
{
	const QString path = pathFor(ref);
	return !path.isEmpty() && (!QFile::exists(path) || QFile::remove(path));
}

} // namespace getup::storage
