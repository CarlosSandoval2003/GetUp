#pragma once
#include <QByteArray>
#include <QString>
#include <QStringList>

#include <optional>

namespace getup::storage {

// Secrets encrypted with Windows DPAPI under the current user (CryptProtectData), one file per opaque ref.
// There is no plaintext fallback: if protection or unprotection fails, the caller asks the user again.
class Vault {
public:
	explicit Vault(QString dir) : dir_(std::move(dir)) {}
	bool store(const QString &ref, const QByteArray &secret, QString *error = nullptr) const;
	std::optional<QByteArray> load(const QString &ref, QString *error = nullptr) const; // nullopt: not stored, or not readable by this user
	bool remove(const QString &ref) const;
	bool contains(const QString &ref) const;
	QStringList refsOf(const QString &id) const; // every ref with this id in it

private:
	QString pathFor(const QString &ref) const; // "" for an invalid ref
	QString dir_;
};

} // namespace getup::storage
