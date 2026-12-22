#pragma once
#include <QList>
#include <QMap>
#include <QObject>
#include <QPair>
#include <QSet>
#include <QString>

// Shortcuts that work while another program has the focus, through Win32 RegisterHotKey: Windows reports the registered
// combinations and nothing else that is typed (no keyboard hook, no polling). Windows gives a combination to one program at a
// time, so while it is registered no other program receives it. Main thread only.
class GlobalHotkeys : public QObject {
	Q_OBJECT
public:
	struct Keys {
		int vk = 0;   // Windows virtual key
		int mods = 0; // MOD_ALT | MOD_CONTROL | MOD_SHIFT
		bool operator==(const Keys &) const = default;
	};
	GlobalHotkeys();
	~GlobalHotkeys() override; // unregisters everything

	static QString name(Keys k);    // "Ctrl+Shift+F9"
	static QString refusal(Keys k); // why this combination must not be taken from every other program; empty when it may
	QSet<QString> set(const QMap<QString, Keys> &wanted); // replaces all registrations; returns the actions Windows refused
	// Capture mode: the next combination pressed in a GetUp window goes to captured() and to nothing else. Nothing stays
	// registered meanwhile, so a shortcut can be pressed again without running it: call set() when captured() arrives.
	void startCapture();
	void stopCapture();
	void arrived(Keys k); // from the window procedure

signals:
	void pressed(const QString &action);
	void captured(int vk, int mods); // 0, 0: Esc, or GetUp lost the focus

protected:
	bool eventFilter(QObject *o, QEvent *e) override;

private:
	void clear();
	void *window_ = nullptr; // message-only HWND: its messages also arrive while a native dialog or a window drag runs its own loop
	QList<QPair<Keys, QString>> registered_; // the Windows id is the position
};
