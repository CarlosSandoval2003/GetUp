#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "GlobalHotkeys.h"

#include <QGuiApplication>
#include <QKeyEvent>

#include <bit>

namespace {
constexpr int kMods = MOD_ALT | MOD_CONTROL | MOD_SHIFT;

QString keyName(int vk)
{
	if (vk >= VK_F1 && vk <= VK_F24)
		return QString("F%1").arg(vk - VK_F1 + 1);
	// Windows names these after another key that shares their scan code (Page Up as "Num 9", Pause as "Right Ctrl").
	static const QMap<int, QString> fixed = {{VK_CANCEL, "Break"}, {VK_PAUSE, "Pause"}, {VK_PRIOR, "Page Up"}, {VK_NEXT, "Page Down"}, {VK_END, "End"}, {VK_HOME, "Home"},
		{VK_LEFT, "Left"}, {VK_UP, "Up"}, {VK_RIGHT, "Right"}, {VK_DOWN, "Down"}, {VK_SNAPSHOT, "Print Screen"}, {VK_INSERT, "Insert"}, {VK_DELETE, "Delete"},
		{VK_NUMLOCK, "Num Lock"}, {VK_VOLUME_MUTE, "Volume Mute"}, {VK_VOLUME_DOWN, "Volume Down"}, {VK_VOLUME_UP, "Volume Up"},
		{VK_MEDIA_NEXT_TRACK, "Next Track"}, {VK_MEDIA_PREV_TRACK, "Previous Track"}, {VK_MEDIA_STOP, "Media Stop"}, {VK_MEDIA_PLAY_PAUSE, "Play/Pause"}};
	if (const QString known = fixed.value(vk); !known.isEmpty())
		return known;
	if (vk >= VK_BROWSER_BACK && vk <= VK_LAUNCH_APP2)
		return QString("Key %1").arg(vk);
	const UINT scan = MapVirtualKeyW(UINT(vk), MAPVK_VK_TO_VSC_EX);
	wchar_t text[64];
	const int n = scan ? GetKeyNameTextW(LONG((scan & 0xff) << 16 | (scan & 0xff00 ? 1u << 24 : 0)), text, 64) : 0; // bit 24: extended key
	return n > 0 ? QString::fromWCharArray(text, n) : QString("Key %1").arg(vk);
}

// What AltGr (Ctrl+Alt to Windows) types with this key on the current keyboard, such as "@"; empty when nothing.
QString altGrText(GlobalHotkeys::Keys k)
{
	BYTE down[256] = {};
	down[VK_CONTROL] = down[VK_MENU] = 0x80;
	down[VK_SHIFT] = k.mods & MOD_SHIFT ? 0x80 : 0;
	wchar_t text[8] = {};
	const int n = ToUnicodeEx(UINT(k.vk), MapVirtualKeyW(UINT(k.vk), MAPVK_VK_TO_VSC), down, text, 8, 1 << 2, GetKeyboardLayout(0)); // bit 2: do not disturb a dead key being typed
	return n != 0 && text[0] > L' ' ? QString(QChar(text[0])) : QString();
}

LRESULT CALLBACK windowProc(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
	if (msg == WM_HOTKEY)
		if (auto *self = reinterpret_cast<GlobalHotkeys *>(GetWindowLongPtrW(w, GWLP_USERDATA)))
			self->arrived({HIWORD(lp), LOWORD(lp) & kMods});
	return DefWindowProcW(w, msg, wp, lp);
}
} // namespace

GlobalHotkeys::GlobalHotkeys()
{
	WNDCLASSW wc{};
	wc.lpfnWndProc = windowProc;
	wc.hInstance = GetModuleHandleW(nullptr);
	wc.lpszClassName = L"GetUpHotkeys";
	RegisterClassW(&wc); // fails harmlessly when it exists already
	const HWND w = CreateWindowExW(0, wc.lpszClassName, nullptr, 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, wc.hInstance, nullptr);
	if (w)
		SetWindowLongPtrW(w, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
	window_ = w;
}

GlobalHotkeys::~GlobalHotkeys()
{
	stopCapture();
	clear();
	if (window_)
		DestroyWindow(static_cast<HWND>(window_));
}

QString GlobalHotkeys::name(Keys k)
{
	return QString(k.mods & MOD_CONTROL ? "Ctrl+" : "") + (k.mods & MOD_ALT ? "Alt+" : "") + (k.mods & MOD_SHIFT ? "Shift+" : "") + keyName(k.vk);
}

QString GlobalHotkeys::refusal(Keys k)
{
	if (k.mods & MOD_WIN)
		return "Windows keeps combinations with the Windows key for itself.";
	if (k.vk < 1 || k.vk > 254 || k.mods & ~kMods)
		return "GetUp cannot use that key.";
	if (k.vk == VK_F12)
		return "Windows reserves F12 for debugging tools. Choose another key.";
	if (k == Keys{VK_F4, MOD_ALT})
		return "Alt+F4 closes windows. Choose another combination.";
	const bool functionKey = k.vk >= VK_F1 && k.vk <= VK_F24;
	if (!functionKey && std::popcount(unsigned(k.mods)) < 2)
		return "Use a function key, or hold two of Ctrl, Alt and Shift, so that typing never sets it off.";
	if ((k.mods & (MOD_CONTROL | MOD_ALT)) == (MOD_CONTROL | MOD_ALT))
		if (const QString typed = altGrText(k); !typed.isEmpty())
			return QString("On this keyboard %1 types %2. Choose another combination.").arg(name(k), typed);
	return {};
}

void GlobalHotkeys::clear()
{
	for (int id = 0; id < registered_.size(); ++id)
		UnregisterHotKey(static_cast<HWND>(window_), id);
	registered_.clear();
}

QSet<QString> GlobalHotkeys::set(const QMap<QString, Keys> &wanted)
{
	stopCapture();
	clear();
	QSet<QString> refused;
	for (auto it = wanted.begin(); it != wanted.end(); ++it) {
		if (window_ && RegisterHotKey(static_cast<HWND>(window_), int(registered_.size()), UINT(it->mods) | MOD_NOREPEAT, UINT(it->vk)))
			registered_.append({*it, it.key()});
		else
			refused.insert(it.key());
	}
	return refused;
}

// By the keys, not the id: a press still in the queue when the registrations change must not run another action.
void GlobalHotkeys::arrived(Keys k)
{
	for (const auto &[keys, action] : registered_)
		if (keys == k)
			return emit pressed(action);
}

void GlobalHotkeys::startCapture()
{
	clear();
	qGuiApp->installEventFilter(this);
}

void GlobalHotkeys::stopCapture() { qGuiApp->removeEventFilter(this); }

bool GlobalHotkeys::eventFilter(QObject *, QEvent *e)
{
	auto finish = [this](Keys k) {
		stopCapture();
		emit captured(k.vk, k.mods);
	};
	switch (e->type()) {
	case QEvent::ShortcutOverride: // GetUp's own window shortcuts stay quiet
		e->accept();
		return true;
	case QEvent::KeyRelease:
		return true;
	case QEvent::KeyPress: {
		const auto *key = static_cast<QKeyEvent *>(e);
		const int vk = int(key->nativeVirtualKey());
		const Qt::KeyboardModifiers m = key->modifiers();
		if (key->isAutoRepeat() || vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU || (vk >= VK_LSHIFT && vk <= VK_RMENU) || vk == VK_LWIN || vk == VK_RWIN)
			return true; // wait for the key that completes the combination
		if (vk == VK_ESCAPE && m == Qt::NoModifier)
			finish({});
		else
			finish({vk, (m & Qt::AltModifier ? MOD_ALT : 0) | (m & Qt::ControlModifier ? MOD_CONTROL : 0) | (m & Qt::ShiftModifier ? MOD_SHIFT : 0) | (m & Qt::MetaModifier ? MOD_WIN : 0)});
		return true;
	}
	case QEvent::MouseButtonPress:
	case QEvent::TouchBegin:
		finish({}); // the user moved on; the click itself goes through
		return false;
	case QEvent::ApplicationStateChange:
		if (static_cast<QApplicationStateChangeEvent *>(e)->applicationState() != Qt::ApplicationActive)
			finish({});
		return false;
	default:
		return false;
	}
}
