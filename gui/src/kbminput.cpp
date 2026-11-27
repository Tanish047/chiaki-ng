// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "kbminput.h"
#include "kbmmouse.h"

#include <QCoreApplication>
#include <QCursor>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QFontMetrics>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLoggingCategory>
#include <QMouseEvent>
#include <QSaveFile>
#include <QSet>
#include <QStyleHints>
#include <QTimer>
#include <QWheelEvent>
#include <QWidget>

#include <cmath>

Q_LOGGING_CATEGORY(chiakiKbm, "chiaki.kbm", QtInfoMsg);

static_assert(static_cast<uint32_t>(kbm::PAD_CROSS) == static_cast<uint32_t>(CHIAKI_CONTROLLER_BUTTON_CROSS), "button bits must match chiaki");
static_assert(static_cast<uint32_t>(kbm::PAD_CIRCLE) == static_cast<uint32_t>(CHIAKI_CONTROLLER_BUTTON_MOON), "button bits must match chiaki");
static_assert(static_cast<uint32_t>(kbm::PAD_SQUARE) == static_cast<uint32_t>(CHIAKI_CONTROLLER_BUTTON_BOX), "button bits must match chiaki");
static_assert(static_cast<uint32_t>(kbm::PAD_TRIANGLE) == static_cast<uint32_t>(CHIAKI_CONTROLLER_BUTTON_PYRAMID), "button bits must match chiaki");
static_assert(static_cast<uint32_t>(kbm::PAD_DPAD_LEFT) == static_cast<uint32_t>(CHIAKI_CONTROLLER_BUTTON_DPAD_LEFT), "button bits must match chiaki");
static_assert(static_cast<uint32_t>(kbm::PAD_DPAD_RIGHT) == static_cast<uint32_t>(CHIAKI_CONTROLLER_BUTTON_DPAD_RIGHT), "button bits must match chiaki");
static_assert(static_cast<uint32_t>(kbm::PAD_DPAD_UP) == static_cast<uint32_t>(CHIAKI_CONTROLLER_BUTTON_DPAD_UP), "button bits must match chiaki");
static_assert(static_cast<uint32_t>(kbm::PAD_DPAD_DOWN) == static_cast<uint32_t>(CHIAKI_CONTROLLER_BUTTON_DPAD_DOWN), "button bits must match chiaki");
static_assert(static_cast<uint32_t>(kbm::PAD_L1) == static_cast<uint32_t>(CHIAKI_CONTROLLER_BUTTON_L1), "button bits must match chiaki");
static_assert(static_cast<uint32_t>(kbm::PAD_R1) == static_cast<uint32_t>(CHIAKI_CONTROLLER_BUTTON_R1), "button bits must match chiaki");
static_assert(static_cast<uint32_t>(kbm::PAD_L3) == static_cast<uint32_t>(CHIAKI_CONTROLLER_BUTTON_L3), "button bits must match chiaki");
static_assert(static_cast<uint32_t>(kbm::PAD_R3) == static_cast<uint32_t>(CHIAKI_CONTROLLER_BUTTON_R3), "button bits must match chiaki");
static_assert(static_cast<uint32_t>(kbm::PAD_OPTIONS) == static_cast<uint32_t>(CHIAKI_CONTROLLER_BUTTON_OPTIONS), "button bits must match chiaki");
static_assert(static_cast<uint32_t>(kbm::PAD_SHARE) == static_cast<uint32_t>(CHIAKI_CONTROLLER_BUTTON_SHARE), "button bits must match chiaki");
static_assert(static_cast<uint32_t>(kbm::PAD_TOUCHPAD) == static_cast<uint32_t>(CHIAKI_CONTROLLER_BUTTON_TOUCHPAD), "button bits must match chiaki");
static_assert(static_cast<uint32_t>(kbm::PAD_PS) == static_cast<uint32_t>(CHIAKI_CONTROLLER_BUTTON_PS), "button bits must match chiaki");

#if !defined(Q_OS_MACOS) && !defined(Q_OS_WIN)
// No native relative mouse on this system: KbmInput re-centres the pointer itself.
bool kbm_mouse_capture_begin(void *, KbmMouseDeltaFn, void *) { return false; }
void kbm_mouse_capture_refresh(void) {}
void kbm_mouse_capture_end(void) {}
void kbm_mouse_set_raw(bool) {}
bool kbm_mouse_is_raw(void) { return false; }
bool kbm_system_keys_block(void *, KbmSystemKeyFn, void *) { return false; }
void kbm_system_keys_unblock(void) {}
void kbm_touchpad_keys_set(bool) {}
int kbm_touchpad_keys_state(void) { return KBM_TOUCHPAD_NOT_KNOWN; }
void kbm_touchpad_keys_recover(void) {}
#endif

// --------------------------------------------------------------------------
// Key names, as written in the settings file
// --------------------------------------------------------------------------
namespace
{

struct QtKeyName
{
	int key;
	const char *name;
};

const QtKeyName KEY_NAMES[] = {
	{ Qt::Key_Space, "space" }, { Qt::Key_Tab, "tab" }, { Qt::Key_Escape, "escape" },
	{ Qt::Key_Return, "return" }, { Qt::Key_Enter, "enter" }, { Qt::Key_Backspace, "backspace" },
	{ Qt::Key_Delete, "delete" }, { Qt::Key_Insert, "insert" }, { Qt::Key_Home, "home" },
	{ Qt::Key_End, "end" }, { Qt::Key_PageUp, "page up" }, { Qt::Key_PageDown, "page down" },
	{ Qt::Key_Up, "up" }, { Qt::Key_Down, "down" }, { Qt::Key_Left, "left" }, { Qt::Key_Right, "right" },
	{ Qt::Key_CapsLock, "caps lock" }, { Qt::Key_NumLock, "numlock" }, { Qt::Key_ScrollLock, "scroll lock" },
	{ Qt::Key_Pause, "pause" }, { Qt::Key_Print, "print screen" }, { Qt::Key_Menu, "menu" },
	{ Qt::Key_Minus, "-" }, { Qt::Key_Equal, "=" }, { Qt::Key_BracketLeft, "[" }, { Qt::Key_BracketRight, "]" },
	{ Qt::Key_Semicolon, ";" }, { Qt::Key_Apostrophe, "'" }, { Qt::Key_Comma, "," }, { Qt::Key_Period, "." },
	{ Qt::Key_Slash, "/" }, { Qt::Key_Backslash, "\\" }, { Qt::Key_QuoteLeft, "`" },
};

// What Shift turns the keys above and the digits into on a US keyboard. A key keeps its
// plain name while Shift is held (Shift is usually a controller button here).
const QtKeyName SHIFTED_KEY_NAMES[] = {
	{ Qt::Key_Backtab, "tab" },
	{ Qt::Key_Exclam, "1" }, { Qt::Key_At, "2" }, { Qt::Key_NumberSign, "3" }, { Qt::Key_Dollar, "4" },
	{ Qt::Key_Percent, "5" }, { Qt::Key_AsciiCircum, "6" }, { Qt::Key_Ampersand, "7" },
	{ Qt::Key_Asterisk, "8" }, { Qt::Key_ParenLeft, "9" }, { Qt::Key_ParenRight, "0" },
	{ Qt::Key_Underscore, "-" }, { Qt::Key_Plus, "=" }, { Qt::Key_BraceLeft, "[" }, { Qt::Key_BraceRight, "]" },
	{ Qt::Key_Colon, ";" }, { Qt::Key_QuoteDbl, "'" }, { Qt::Key_Less, "," }, { Qt::Key_Greater, "." },
	{ Qt::Key_Question, "/" }, { Qt::Key_Bar, "\\" }, { Qt::Key_AsciiTilde, "`" },
};

// Keys on the number pad
const QtKeyName KEYPAD_NAMES[] = {
	{ Qt::Key_0, "[0]" }, { Qt::Key_1, "[1]" }, { Qt::Key_2, "[2]" }, { Qt::Key_3, "[3]" }, { Qt::Key_4, "[4]" },
	{ Qt::Key_5, "[5]" }, { Qt::Key_6, "[6]" }, { Qt::Key_7, "[7]" }, { Qt::Key_8, "[8]" }, { Qt::Key_9, "[9]" },
	{ Qt::Key_Asterisk, "[*]" }, { Qt::Key_Plus, "[+]" }, { Qt::Key_Minus, "[-]" },
	{ Qt::Key_Slash, "[/]" }, { Qt::Key_Period, "[.]" },
};

const char *const MODIFIER_NAMES[] = {
	"left shift", "right shift", "left ctrl", "right ctrl", "left alt", "right alt", "left meta", "right meta",
};

const char *const MOUSE_NAMES[] = {
	"mouse_left", "mouse_middle", "mouse_right", "mouse_x1", "mouse_x2", "wheel_up", "wheel_down",
};

/// Is this the right-hand Shift, Ctrl, Alt or Command/Windows key? Qt reports both sides
/// as the same key, so the operating system's own key code decides.
bool IsRightSide(const QKeyEvent *event)
{
#if defined(Q_OS_WIN)
	// scan code of the key; keys with the "extended" flag carry a value above 0xff
	const quint32 scan = event->nativeScanCode();
	switch(event->key())
	{
		case Qt::Key_Shift:
			return (scan & 0xff) == 0x36;
		case Qt::Key_Control:
		case Qt::Key_Alt:
			return scan > 0xff;
		case Qt::Key_Meta:
			return (scan & 0xff) == 0x5c;
		default:
			return false;
	}
#elif defined(Q_OS_MACOS)
	// macOS virtual key codes: right Command, right Shift, right Option, right Control
	switch(event->nativeVirtualKey())
	{
		case 0x36:
		case 0x3c:
		case 0x3d:
		case 0x3e:
			return true;
		default:
			return false;
	}
#else
	// X11 key symbols: Shift_R, Control_R, Meta_R, Alt_R, Super_R
	switch(event->nativeVirtualKey())
	{
		case 0xffe2:
		case 0xffe4:
		case 0xffe8:
		case 0xffea:
		case 0xffec:
			return true;
		default:
			return false;
	}
#endif
}

/// The KbmInput whose native mouse capture is active (kbmmouse keeps one capture at a time).
KbmInput *g_native_owner = nullptr;

/// Identifies the physical key, so a release always matches its press even when Shift
/// changed what the key types in between.
quint64 PhysicalId(const QKeyEvent *event)
{
	const quint64 scan = event->nativeScanCode();
	const quint64 vk = event->nativeVirtualKey();
	if(scan)
		return (quint64(1) << 62) | scan;
	if(vk)
		return (quint64(1) << 61) | vk;
	return (quint64(1) << 63) | quint64(event->key());
}

ChiakiControllerState ToChiaki(const kbm::PadState &pad)
{
	ChiakiControllerState state;
	chiaki_controller_state_set_idle(&state);
	state.buttons = pad.buttons;
	state.l2_state = pad.l2;
	state.r2_state = pad.r2;
	state.left_x = pad.left_x;
	state.left_y = pad.left_y;
	state.right_x = pad.right_x;
	state.right_y = pad.right_y;
	if(pad.touch)
	{
		// The second finger slot: a real controller's finger takes the first one, and the
		// two are merged slot by slot.
		state.touches[1].id = static_cast<int8_t>(pad.touch_id & 0x7f);
		state.touches[1].x = pad.touch_x;
		state.touches[1].y = pad.touch_y;
	}
	return state;
}

} // namespace

// --------------------------------------------------------------------------
// Short note on top of the stream ("Keyboard and mouse ON"). A separate small window,
// like the stats overlay, so it shows whichever way the picture is drawn.
// --------------------------------------------------------------------------
class KbmToast : public QWidget
{
	public:
		KbmToast() : QWidget(nullptr)
		{
			setWindowFlags(Qt::ToolTip | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint
				| Qt::WindowDoesNotAcceptFocus | Qt::WindowTransparentForInput);
			setAttribute(Qt::WA_TranslucentBackground);
			setAttribute(Qt::WA_ShowWithoutActivating);
			setAttribute(Qt::WA_TransparentForMouseEvents);
			setFocusPolicy(Qt::NoFocus);
			auto *layout = new QHBoxLayout(this);
			layout->setContentsMargins(0, 0, 0, 0);
			label = new QLabel(this);
			label->setTextFormat(Qt::PlainText);
			QFont font = label->font();
			font.setPixelSize(15);
			label->setFont(font); // set here, not in the style sheet, so the width can be measured
			label->setStyleSheet(QStringLiteral(
				"QLabel { color: white; background: rgba(0, 0, 0, 175); border-radius: 8px;"
				" padding: 8px 14px; }"));
			layout->addWidget(label);
			hide_timer.setSingleShot(true);
			connect(&hide_timer, &QTimer::timeout, this, &QWidget::hide);
		}

		/// keep_focus: put the keyboard back on the owner afterwards. Only wanted while the
		/// mouse is captured; when a menu is opening the focus belongs to the menu.
		void ShowOver(QWindow *owner, const QString &text, bool keep_focus)
		{
			if(!owner || !owner->isVisible())
				return;
			// long notes (a mistake in the settings file) wrap instead of running off the window
			const int max_width = qMax(260, qMin(owner->width() - 40, 760));
			const int padding = 2 * 14 + 4;
			const int natural = QFontMetrics(label->font()).boundingRect(
				QRect(0, 0, max_width - padding, 10000), Qt::TextWordWrap, text).width() + padding;
			label->setWordWrap(true);
			label->setFixedWidth(qMin(max_width, natural + 12));
			label->setText(text);
			adjustSize();
			const QRect g = owner->geometry();
			move(g.x() + (g.width() - width()) / 2, g.y() + 28);
			if(!isVisible())
				show();
			if(QWindow *handle = windowHandle())
				handle->setTransientParent(owner);
			if(keep_focus)
				owner->requestActivate();
			hide_timer.start(text.size() > 80 ? 7000 : 2600);
		}

	private:
		QLabel *label;
		QTimer hide_timer;
};

// --------------------------------------------------------------------------
// KbmInput
// --------------------------------------------------------------------------
KbmInput::KbmInput(QObject *parent) : QObject(parent)
{
#ifdef Q_OS_MACOS
	kbm::UseMacDefaults(true); // L3 on the Option key: Control with the arrows is Mission Control's
#endif
	settings = kbm::DefaultSettings();
	RebuildMapper();
	clock.start();
	// a touchpad level that a run which ended without warning left changed goes back now
	static bool recovered = false;
	if(!recovered)
	{
		recovered = true;
		kbm_touchpad_keys_recover();
	}
	tick_timer = new QTimer(this);
	tick_timer->setTimerType(Qt::PreciseTimer);
	connect(tick_timer, &QTimer::timeout, this, &KbmInput::Tick);
	if(qGuiApp)
	{
		connect(qGuiApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
			if(state != Qt::ApplicationActive && captured)
				ReleaseCapture();
		});
	}
}

KbmInput::~KbmInput()
{
	if(captured)
	{
		EndNativeMouse();
		BlockSystemKeys(false);
		if(capture_window)
			capture_window->setCursor(Qt::ArrowCursor);
	}
	delete toast;
}

QString KbmInput::SettingsPath()
{
	const QString from_env = qEnvironmentVariable("CHIAKI_KBM_SETTINGS");
	if(!from_env.isEmpty())
		return from_env;
	return QDir::home().filePath(QStringLiteral("ps5_kbm_settings.toml"));
}

void KbmInput::LoadSettings(const QString &path)
{
	settings_file = path.isEmpty() ? SettingsPath() : path;
	settings_problem.clear();

	QFile file(settings_file);
	if(!file.exists())
	{
		// first use: write the defaults so there is a file to edit
		if(file.open(QIODevice::WriteOnly))
		{
			file.write(kbm::DefaultSettingsText());
			file.close();
			qCInfo(chiakiKbm) << "Created keyboard and mouse settings:" << settings_file;
		}
		else
			qCWarning(chiakiKbm) << "Could not create" << settings_file << ":" << file.errorString();
	}

	kbm::Settings loaded = kbm::DefaultSettings();
	if(file.open(QIODevice::ReadOnly))
	{
		const QByteArray text = file.readAll();
		file.close();
		std::string error;
		if(!kbm::ParseSettings(text.toStdString(), &loaded, &error))
		{
			settings_problem = tr("%1, %2. The default keys are used until this is fixed.")
				.arg(QFileInfo(settings_file).fileName(), QString::fromStdString(error));
			qCWarning(chiakiKbm).noquote() << settings_problem;
		}
	}
	else if(file.exists())
	{
		settings_problem = tr("Could not read %1 (%2). The default keys are used.")
			.arg(settings_file, file.errorString());
		qCWarning(chiakiKbm).noquote() << settings_problem;
	}
	for(const std::string &warning : loaded.warnings)
		qCWarning(chiakiKbm).noquote() << "Settings note:" << QString::fromStdString(warning);
	UseSettings(loaded);
}

void KbmInput::UseSettings(const kbm::Settings &new_settings)
{
	if(captured)
		ReleaseCapture();
	settings = new_settings;
	RebuildMapper();
	emit SettingsChanged();
}

void KbmInput::RebuildMapper()
{
	mapper.reset(new kbm::Mapper(settings));
	hotkey_for_name.clear();
	for(const auto &hotkey : settings.hotkeys)
	{
		for(const std::string &name : hotkey.second)
			hotkey_for_name.insert(QString::fromStdString(name), QString::fromStdString(hotkey.first));
	}
	pressed.clear();
	last_state = kbm::PadState();
}

QString KbmInput::KeyName(const QKeyEvent *event)
{
	const int key = event->key();
	if(key >= Qt::Key_A && key <= Qt::Key_Z)
		return QString(QLatin1Char(static_cast<char>('a' + (key - Qt::Key_A))));
	if(event->modifiers() & Qt::KeypadModifier)
	{
		for(const QtKeyName &k : KEYPAD_NAMES)
		{
			if(k.key == key)
				return QString::fromLatin1(k.name);
		}
	}
	if(key >= Qt::Key_0 && key <= Qt::Key_9)
		return QString(QLatin1Char(static_cast<char>('0' + (key - Qt::Key_0))));
	if(key >= Qt::Key_F1 && key <= Qt::Key_F35)
		return QStringLiteral("f%1").arg(key - Qt::Key_F1 + 1);

#ifdef Q_OS_MACOS
	// On a Mac, Qt calls the Command key "Control" and the Control key "Meta"
	const bool swapped = !QCoreApplication::testAttribute(Qt::AA_MacDontSwapCtrlAndMeta);
#else
	const bool swapped = false;
#endif
	const bool right = IsRightSide(event);
	switch(key)
	{
		case Qt::Key_Shift:
			return right ? QStringLiteral("right shift") : QStringLiteral("left shift");
		case Qt::Key_Control:
			if(swapped)
				return right ? QStringLiteral("right meta") : QStringLiteral("left meta");
			return right ? QStringLiteral("right ctrl") : QStringLiteral("left ctrl");
		case Qt::Key_Meta:
			if(swapped)
				return right ? QStringLiteral("right ctrl") : QStringLiteral("left ctrl");
			return right ? QStringLiteral("right meta") : QStringLiteral("left meta");
		case Qt::Key_Super_L:
			return QStringLiteral("left meta");
		case Qt::Key_Super_R:
			return QStringLiteral("right meta");
		case Qt::Key_Alt:
			return right ? QStringLiteral("right alt") : QStringLiteral("left alt");
		case Qt::Key_AltGr:
			return QStringLiteral("right alt");
		default:
			break;
	}

	for(const QtKeyName &k : KEY_NAMES)
	{
		if(k.key == key)
			return QString::fromLatin1(k.name);
	}
	for(const QtKeyName &k : SHIFTED_KEY_NAMES)
	{
		if(k.key == key)
			return QString::fromLatin1(k.name);
	}

	// A character from a non-Latin keyboard layout: name the key by where it is instead,
	// so the bindings keep working whichever layout is switched on.
	if(key > 0 && key < 0x01000000)
	{
#if defined(Q_OS_WIN)
		return NameFromWindowsVirtualKey(event->nativeVirtualKey());
#elif defined(Q_OS_MACOS)
		return NameFromMacVirtualKey(event->nativeVirtualKey());
#endif
	}
	return QString();
}

QString KbmInput::NameFromWindowsVirtualKey(quint32 vk)
{
	// Windows virtual-key codes keep their Latin letter on non-Latin layouts
	if(vk >= 0x41 && vk <= 0x5a)
		return QString(QLatin1Char(static_cast<char>('a' + (vk - 0x41))));
	if(vk >= 0x30 && vk <= 0x39)
		return QString(QLatin1Char(static_cast<char>('0' + (vk - 0x30))));
	switch(vk)
	{
		case 0xba: return QStringLiteral(";");
		case 0xbb: return QStringLiteral("=");
		case 0xbc: return QStringLiteral(",");
		case 0xbd: return QStringLiteral("-");
		case 0xbe: return QStringLiteral(".");
		case 0xbf: return QStringLiteral("/");
		case 0xc0: return QStringLiteral("`");
		case 0xdb: return QStringLiteral("[");
		case 0xdc: return QStringLiteral("\\");
		case 0xdd: return QStringLiteral("]");
		case 0xde: return QStringLiteral("'");
		default: return QString();
	}
}

QString KbmInput::NameFromMacVirtualKey(quint32 vk)
{
	// macOS virtual key codes name a position on the keyboard (kVK_ANSI_A = 0x00 ...)
	static const char *const names[] = {
		"a", "s", "d", "f", "h", "g", "z", "x", "c", "v", nullptr, "b", "q", "w", "e", "r",       // 0x00
		"y", "t", "1", "2", "3", "4", "6", "5", "=", "9", "7", "-", "8", "0", "]", "o",           // 0x10
		"u", "[", "i", "p", nullptr, "l", "j", "'", "k", ";", "\\", ",", "/", "n", "m", ".",      // 0x20
		nullptr, nullptr, "`",                                                                   // 0x30
	};
	if(vk >= sizeof(names) / sizeof(names[0]) || !names[vk])
		return QString();
	return QString::fromLatin1(names[vk]);
}

QString KbmInput::MouseButtonName(Qt::MouseButton button)
{
	switch(button)
	{
		case Qt::LeftButton: return QStringLiteral("mouse_left");
		case Qt::RightButton: return QStringLiteral("mouse_right");
		case Qt::MiddleButton: return QStringLiteral("mouse_middle");
		case Qt::BackButton: return QStringLiteral("mouse_x1");
		case Qt::ForwardButton: return QStringLiteral("mouse_x2");
		default: return QString();
	}
}

QStringList KbmInput::KnownKeyNames()
{
	QStringList names;
	for(char c = 'a'; c <= 'z'; c++)
		names.append(QString(QLatin1Char(c)));
	for(char c = '0'; c <= '9'; c++)
		names.append(QString(QLatin1Char(c)));
	for(int i = 1; i <= 35; i++)
		names.append(QStringLiteral("f%1").arg(i));
	for(const QtKeyName &k : KEY_NAMES)
		names.append(QString::fromLatin1(k.name));
	for(const QtKeyName &k : KEYPAD_NAMES)
		names.append(QString::fromLatin1(k.name));
	for(const char *name : MODIFIER_NAMES)
		names.append(QString::fromLatin1(name));
	return names;
}

bool KbmInput::IsKnownInputName(const QString &name)
{
	static const QSet<QString> known = []() {
		QSet<QString> set;
		for(const QString &n : KnownKeyNames())
			set.insert(n);
		for(const char *n : MOUSE_NAMES)
			set.insert(QString::fromLatin1(n));
		return set;
	}();
	return known.contains(name);
}

QString KbmInput::DescribeTargets(const QString &name) const
{
	const std::vector<kbm::Target> *targets = mapper->TargetsFor(name.toStdString());
	if(!targets)
		return tr("not bound");
	QStringList parts;
	for(kbm::Target target : *targets)
		parts.append(QString::fromLatin1(kbm::TargetName(target)));
	return parts.join(QStringLiteral(" + "));
}

QString KbmInput::HotkeyLabel(const QString &action) const
{
	auto it = settings.hotkeys.find(action.toStdString());
	if(it == settings.hotkeys.end() || it->second.empty())
		return QString();
	return QString::fromStdString(it->second.front()).toUpper();
}

bool KbmInput::HandleWindowEvent(QWindow *window, QEvent *event, bool ui_has_input)
{
	seen_window = window;
	event_ns = clock.nsecsElapsed();
	if(!settings.enabled)
		return false;
	if(ui_has_input)
	{
		// a menu or dialog needs the pointer and the keys
		if(captured)
			ReleaseCapture();
		return false;
	}

	switch(event->type())
	{
		// A key, a button or the wheel changes the controller state at once, not at the next
		// tick of the timer (up to 4 ms later): StepNow works it out and sends it on.
		case QEvent::KeyPress:
		case QEvent::KeyRelease:
		{
			const bool used = HandleKey(window, static_cast<QKeyEvent *>(event));
			StepNow();
			return used;
		}
		case QEvent::MouseButtonPress:
		case QEvent::MouseButtonDblClick:
		case QEvent::MouseButtonRelease:
		{
			const bool used = HandleMouseButton(window, static_cast<QMouseEvent *>(event));
			StepNow();
			return used;
		}
		case QEvent::MouseMove:
			return HandleMouseMove(window, static_cast<QMouseEvent *>(event));
		case QEvent::Wheel:
		{
			const bool used = HandleWheel(static_cast<QWheelEvent *>(event));
			StepNow();
			return used;
		}
		case QEvent::FocusOut:
		case QEvent::WindowDeactivate:
			if(captured)
			{
				// Checked a moment later: the on-screen note can take the focus for an
				// instant, and that must not end the capture.
				QPointer<QWindow> w(window);
				QTimer::singleShot(150, this, [this, w]() {
					if(captured && (!w || !w->isActive()))
						ReleaseCapture();
				});
			}
			return false;
		case QEvent::Resize:
		case QEvent::Move:
			if(captured && native_mouse)
			{
				// the middle of the window moved: hold the pointer there again
				QPointer<QWindow> w(window);
				QTimer::singleShot(0, this, [this, w]() {
					if(captured && native_mouse && w && g_native_owner == this)
					{
						capture_start_ns = clock.nsecsElapsed();
						native_mouse = kbm_mouse_capture_begin(reinterpret_cast<void *>(w->winId()), &KbmInput::NativeMouseDelta, this);
						if(!native_mouse)
							g_native_owner = nullptr;
					}
				});
			}
			return false;
		case QEvent::Hide:
		case QEvent::Close:
			if(captured)
				ReleaseCapture();
			return false;
		default:
			return false;
	}
}

bool KbmInput::HandleKey(QWindow *window, QKeyEvent *event)
{
	// events made by the application itself (controller navigation) are not key presses
	if(!event->spontaneous())
		return false;

	bool press = event->type() == QEvent::KeyPress;
	const quint64 id = PhysicalId(event);
	// QT_LOGGING_RULES="chiaki.kbm.debug=true" shows every key as the system reports it
	qCDebug(chiakiKbm).nospace() << (press ? "key down" : "key up") << " name=" << KeyName(event)
		<< " qt=0x" << Qt::hex << event->key() << " scan=0x" << event->nativeScanCode()
		<< " vk=0x" << event->nativeVirtualKey() << Qt::dec << " repeat=" << event->isAutoRepeat()
		<< " captured=" << captured;

	// the console is asking for text: the keys type
	if(captured && typing)
		return HandleTypingKey(window, event);

	if(event->isAutoRepeat())
	{
		if(!captured)
			return false;
		// A key that was already held when capture started never sent a press here.
		// Its first repeat counts as that press, so walking carries on without letting go.
		if(press && !pressed.contains(id))
		{
			const QString held = KeyName(event);
			if(!held.isEmpty() && !hotkey_for_name.contains(held) && mapper->IsBound(held.toStdString()))
			{
				pressed.insert(id, held);
				mapper->InputDown(held.toStdString());
			}
		}
		return true;
	}

	if(caps_lock_switches && event->key() == Qt::Key_CapsLock)
	{
		// one event per switch of the Caps Lock light: make each a short press
		if(captured && !hotkey_for_name.contains(QStringLiteral("caps lock")))
		{
			mapper->Pulse("caps lock", static_cast<double>(clock.nsecsElapsed()) / 1e9);
			emit InputSeen(QStringLiteral("caps lock"), DescribeTargets(QStringLiteral("caps lock")));
			return true;
		}
		press = true; // as a hotkey, switching the light off is a press as well
	}
	if(!press)
	{
		QString name = pressed.take(id);
		if(name.isEmpty())
			name = KeyName(event);
		if(!name.isEmpty())
			mapper->InputUp(name.toStdString());
		return captured;
	}

	const QString name = KeyName(event);
	const QString action = name.isEmpty() ? QString() : hotkey_for_name.value(name);
	if(action == QLatin1String("toggle_capture"))
	{
		SetCapture(window, !captured);
		return true;
	}
	if(action == QLatin1String("settings"))
	{
		// the settings screen needs the pointer. No note on the picture for this release:
		// it would lie across the screen that is about to open.
		if(captured)
		{
			quiet = true;
			ReleaseCapture();
			quiet = false;
		}
		if(toast)
			toast->hide();
		emit SettingsRequested();
		return true;
	}
	if(!captured)
		return false;
	if(!action.isEmpty())
	{
		HandleHotkey(action);
		return true;
	}
	if(name.isEmpty())
		return true;
	if(!mapper->IsBound(name.toStdString()))
	{
		emit InputSeen(name, DescribeTargets(name));
		// F11 keeps switching full screen while playing, unless it has been given a job
		return event->key() != Qt::Key_F11;
	}
	pressed.insert(id, name);
	mapper->InputDown(name.toStdString());
	emit InputSeen(name, DescribeTargets(name));
	return true;
}

void KbmInput::ReleaseHeldKeys()
{
	for(const QString &name : std::as_const(pressed))
		mapper->InputUp(name.toStdString());
	pressed.clear();
}

bool KbmInput::HandleTypingKey(QWindow *window, QKeyEvent *event)
{
	const quint64 id = PhysicalId(event);
	if(event->type() != QEvent::KeyPress)
	{
		held_into_typing.remove(id);
		return true;
	}
	// A key that was held as a button when the console asked for text is still down. Its
	// key repeat must not type: W held for walking would write "wwww".
	if(event->isAutoRepeat() && held_into_typing.contains(id))
		return true;
	if(!event->isAutoRepeat() && hotkey_for_name.value(KeyName(event)) == QLatin1String("toggle_capture"))
	{
		SetCapture(window, false);
		return true;
	}
	switch(event->key())
	{
		case Qt::Key_Return:
		case Qt::Key_Enter:
			if(!event->isAutoRepeat())
			{
				typing = false; // the console closes its keyboard; should it open again, it says so
				emit ConsoleTextAccepted();
			}
			return true;
		case Qt::Key_Escape:
			if(!event->isAutoRepeat())
			{
				typing = false;
				emit ConsoleTextRejected();
			}
			return true;
		case Qt::Key_Backspace:
			if(!typed.isEmpty())
			{
				// a character outside the basic plane takes two places
				typed.chop(typed.size() >= 2 && typed.at(typed.size() - 1).isLowSurrogate() && typed.at(typed.size() - 2).isHighSurrogate() ? 2 : 1);
				emit ConsoleTextChanged(typed);
			}
			return true;
		default:
			break;
	}
	QString add;
	const QString text = event->text();
	for(const QChar c : text)
	{
		if(c.isPrint() || c.isSurrogate())
			add += c;
	}
	if(!add.isEmpty() && typed.size() + add.size() <= 500)
	{
		typed += add;
		emit ConsoleTextChanged(typed);
	}
	return true;
}

void KbmInput::ConsoleKeyboardOpened(const QString &text)
{
	typing = true;
	typed = text;
	held_into_typing.clear();
	for(auto it = pressed.constBegin(); it != pressed.constEnd(); ++it)
		held_into_typing.insert(it.key());
	ReleaseHeldKeys(); // a key held as a button must not stay pressed while it types
	if(captured)
		Notify(tr("The console asks for text. Type it: Enter sends, Esc cancels."));
}

void KbmInput::ConsoleKeyboardText(const QString &text)
{
	if(typing)
		typed = text;
}

void KbmInput::ConsoleKeyboardClosed()
{
	typing = false;
	typed.clear();
	held_into_typing.clear();
}

bool KbmInput::MouseIsRaw() const
{
	return captured && native_mouse && kbm_mouse_is_raw();
}

bool KbmInput::SwitchProfile(const QString &name, QString *problem)
{
	QString local_problem;
	if(!problem)
		problem = &local_problem;
	QFile in(settings_file);
	if(settings_file.isEmpty() || !in.open(QIODevice::ReadOnly))
	{
		*problem = tr("the settings file could not be read");
		return false;
	}
	const std::string text = in.readAll().toStdString();
	in.close();
	const std::string wanted = name.trimmed().toLower().toStdString();
	kbm::Settings loaded;
	std::string error;
	if(!kbm::ParseSettings(text, &loaded, &error, &wanted))
	{
		*problem = tr("the settings file has a mistake (%1)").arg(QString::fromStdString(error));
		return false;
	}
	if(loaded.profile != wanted)
	{
		*problem = tr("there is no key set \"%1\" in the settings file").arg(name.trimmed().toLower());
		return false;
	}
	// remember the choice in the file
	const std::string updated = kbm::SetProfileInSettingsText(text, wanted);
	QSaveFile out(settings_file);
	if(!out.open(QIODevice::WriteOnly) || out.write(updated.data(), static_cast<qint64>(updated.size())) != static_cast<qint64>(updated.size()) || !out.commit())
		qCWarning(chiakiKbm) << "Could not write the key set in use to" << settings_file;
	// capture stays on; keys held under the old set are let go
	settings = loaded;
	settings_problem.clear();
	RebuildMapper();
	pressed.clear();
	wheel_acc = 0;
	last_state = kbm::PadState();
	emit ProfileChanged(Profile());
	emit SettingsChanged();
	emit StateChanged();
	return true;
}

void KbmInput::SystemKey(void *user, int right, int down)
{
	// a Windows key that was kept from the system: it can be bound like any other key
	KbmInput *self = static_cast<KbmInput *>(user);
	if(!self || !self->captured || self->typing)
		return;
	self->event_ns = self->clock.nsecsElapsed();
	const QString name = right ? QStringLiteral("right meta") : QStringLiteral("left meta");
	if(down)
	{
		self->mapper->InputDown(name.toStdString());
		emit self->InputSeen(name, self->DescribeTargets(name));
	}
	else
		self->mapper->InputUp(name.toStdString());
	self->StepNow();
}

QStringList KbmInput::HeldInputs() const
{
	QStringList names;
	for(const std::string &name : mapper->Held())
		names.append(QString::fromStdString(name));
	return names;
}

void KbmInput::BlockSystemKeys(bool on)
{
	if(on && settings.block_system_keys && capture_window)
		system_keys_blocked = kbm_system_keys_block(reinterpret_cast<void *>(capture_window->winId()), &KbmInput::SystemKey, this);
	else
	{
		kbm_system_keys_unblock();
		system_keys_blocked = false;
	}
}

bool KbmInput::HandleMouseButton(QWindow *window, QMouseEvent *event)
{
	if(event->source() != Qt::MouseEventNotSynthesized)
		return captured; // made from a touch, not a mouse
	const QString name = MouseButtonName(event->button());
	qCDebug(chiakiKbm).nospace() << "mouse " << (event->type() == QEvent::MouseButtonRelease ? "up" : event->type() == QEvent::MouseButtonDblClick ? "double click" : "down")
		<< " name=" << name << " captured=" << captured;

	if(event->type() == QEvent::MouseButtonRelease)
	{
		if(!name.isEmpty())
			mapper->InputUp(name.toStdString());
		return captured;
	}

	// a press; the second press of a double click arrives as MouseButtonDblClick
	if(!captured)
	{
		if(settings.click_to_capture && event->button() == Qt::LeftButton)
		{
			SetCapture(window, true);
			capture_click_ns = captured ? clock.nsecsElapsed() : -1;
			return true;
		}
		return false;
	}
	// Double-clicking to capture must not fire a shot: a second left click that follows the
	// capturing click within the system's double-click time belongs to it. A plain window
	// receives that second click as a press followed by a double-click event; a widget
	// receives the double-click event alone. Both are swallowed.
	if(capture_click_ns >= 0)
	{
		const qint64 interval_ns = qint64(QGuiApplication::styleHints()->mouseDoubleClickInterval()) * 1000000;
		if(event->button() == Qt::LeftButton && clock.nsecsElapsed() - capture_click_ns < interval_ns)
		{
			if(event->type() == QEvent::MouseButtonDblClick)
				capture_click_ns = -1; // the double click is complete
			return true;
		}
		capture_click_ns = -1;
	}
	if(!name.isEmpty())
	{
		mapper->InputDown(name.toStdString());
		emit InputSeen(name, DescribeTargets(name));
	}
	return true;
}

bool KbmInput::HandleMouseMove(QWindow *window, QMouseEvent *event)
{
	if(!captured)
		return false;
	if(native_mouse || !window)
		return true; // movement arrives through NativeMouseDelta

	// No native relative mouse: measure how far the pointer left the middle of the window
	// and put it back. The move event caused by putting it back has a distance of zero.
	const QPoint centre = window->mapToGlobal(QPoint(window->width() / 2, window->height() / 2));
	const QPointF moved = event->globalPosition() - QPointF(centre);
	if(!moved.isNull())
	{
		mapper->FeedMouse(moved.x(), moved.y());
		QCursor::setPos(centre);
	}
	return true;
}

bool KbmInput::HandleWheel(QWheelEvent *event)
{
	if(!captured)
		return false;
	if(event->phase() == Qt::ScrollMomentum)
		return true; // the glide after a trackpad swipe is not more wheel notches
	int dy = event->angleDelta().y();
	if(event->inverted())
		dy = -dy; // "natural scrolling": keep wheel_up meaning the wheel turned up
	wheel_acc += dy;
	const double now_s = static_cast<double>(clock.nsecsElapsed()) / 1e9;
	int pulses = 0;
	while(wheel_acc >= 120 && pulses < 4)
	{
		wheel_acc -= 120;
		pulses++;
		mapper->Pulse("wheel_up", now_s);
		emit InputSeen(QStringLiteral("wheel_up"), DescribeTargets(QStringLiteral("wheel_up")));
	}
	while(wheel_acc <= -120 && pulses < 4)
	{
		wheel_acc += 120;
		pulses++;
		mapper->Pulse("wheel_down", now_s);
		emit InputSeen(QStringLiteral("wheel_down"), DescribeTargets(QStringLiteral("wheel_down")));
	}
	if(pulses == 4)
		wheel_acc = 0;
	return true;
}

void KbmInput::NativeMouseDelta(void *user, double dx, double dy)
{
	KbmInput *self = static_cast<KbmInput *>(user);
	if(!self->captured || g_native_owner != self)
		return;
	// Moving the pointer to the middle of the window when capture starts can be reported
	// as one large movement: ignore what arrives in the first instant.
	if(self->clock.nsecsElapsed() - self->capture_start_ns < 30000000)
		return;
	self->mapper->FeedMouse(dx, dy);
}

void KbmInput::EndNativeMouse()
{
	// Only the object that started the native capture may end it. A session that is being
	// deleted must not take the mouse away from the one that has just started.
	if(native_mouse && g_native_owner == this)
	{
		kbm_mouse_capture_end();
		g_native_owner = nullptr;
	}
	native_mouse = false;
}

void KbmInput::SetCapture(QWindow *window, bool on)
{
	if(on == captured)
		return;
	if(on && (!window || !settings.enabled))
		return;

	captured = on;
	mapper->ReleaseAll();
	pressed.clear();
	wheel_acc = 0;

	if(on)
	{
		capture_window = window;
		window->setCursor(Qt::BlankCursor);
		kbm_mouse_set_raw(settings.mouse.raw);
		kbm_touchpad_keys_set(settings.touchpad_with_keys);
		native_mouse = kbm_mouse_capture_begin(reinterpret_cast<void *>(window->winId()), &KbmInput::NativeMouseDelta, this);
		if(native_mouse)
			g_native_owner = this;
		else
			QCursor::setPos(window->mapToGlobal(QPoint(window->width() / 2, window->height() / 2)));
		touchpad_keys = native_mouse ? kbm_touchpad_keys_state() : int(KBM_TOUCHPAD_NOT_KNOWN);
		last_tick_ns = last_full_ns = last_refresh_ns = capture_start_ns = clock.nsecsElapsed();
		tick_timer->start(qMax(1, qRound(1000.0 / settings.tick_hz)));
		BlockSystemKeys(true);
		const QString key = HotkeyLabel(QStringLiteral("toggle_capture"));
		QString text = key.isEmpty()
			? tr("Keyboard and mouse ON.")
			: tr("Keyboard and mouse ON. %1 gives the mouse back.").arg(key);
		if(!settings.profile.empty())
			text += QStringLiteral(" ") + tr("Key set: %1.").arg(Profile());
		if(typing)
			text += QStringLiteral("\n") + tr("The console asks for text. Type it: Enter sends, Esc cancels.");
		if(!settings_problem.isEmpty())
			text += QStringLiteral("\n") + settings_problem;
		if(touchpad_keys == KBM_TOUCHPAD_HELD_BACK)
		{
			// otherwise a shot that does not fire while walking looks like a fault of the keys
			text += QStringLiteral("\n") + tr("Touchpad: Windows ignores its taps for a moment after each key press. "
				"For play, set Touchpad sensitivity to Most sensitive in Windows' settings, or use a mouse.");
		}
#if defined(Q_OS_MACOS) || defined(Q_OS_WIN)
		if(!native_mouse)
		{
			// should not happen; say so instead of leaving a mouse that aims badly unexplained
			qCWarning(chiakiKbm) << "Reading the mouse from the operating system did not start; using basic mode";
			text += QStringLiteral("\n") + tr("Mouse is in basic mode: reading it from the system did not start.");
		}
#endif
		Notify(text);
	}
	else
	{
		tick_timer->stop();
		EndNativeMouse();
		touchpad_keys = KBM_TOUCHPAD_NOT_KNOWN;
		BlockSystemKeys(false);
		held_into_typing.clear(); // key releases are not seen from here on
		capture_click_ns = -1;
		if(capture_window)
			capture_window->setCursor(Qt::ArrowCursor);
		Notify(settings.click_to_capture
			? tr("Keyboard and mouse OFF. Click the picture to turn it on.")
			: tr("Keyboard and mouse OFF."));
	}

	last_state = kbm::PadState();
	emit CaptureChanged(captured);
	emit StateChanged();
}

void KbmInput::HandleHotkey(const QString &action)
{
	kbm::MouseAim &aim = mapper->Aim();
	if(action == QLatin1String("speed_up"))
	{
		aim.SpeedUp();
		Notify(tr("Aim faster (full_speed %1)").arg(qRound(aim.GetSettings().full_speed)));
	}
	else if(action == QLatin1String("speed_down"))
	{
		aim.SpeedDown();
		Notify(tr("Aim slower (full_speed %1)").arg(qRound(aim.GetSettings().full_speed)));
	}
	else if(action == QLatin1String("curve_up"))
	{
		aim.CurveUp();
		Notify(tr("Aim curve up (exponent %1)").arg(aim.GetSettings().exponent, 0, 'f', 2));
	}
	else if(action == QLatin1String("curve_down"))
	{
		aim.CurveDown();
		Notify(tr("Aim curve down (exponent %1)").arg(aim.GetSettings().exponent, 0, 'f', 2));
	}
	else if(action == QLatin1String("save_settings"))
		SaveAimSettings();
	else if(action == QLatin1String("next_profile"))
	{
		// the default set, then every named set in the file, then round again
		QStringList sets { QString() };
		for(const std::string &name : settings.profiles)
			sets.append(QString::fromStdString(name));
		if(sets.size() < 2)
		{
			const QString key = HotkeyLabel(QStringLiteral("settings"));
			Notify(key.isEmpty() ? tr("There is only the default key set.")
				: tr("There is only the default key set. %1 opens the settings, where more can be added.").arg(key));
		}
		else
		{
			const QString next = sets.at((sets.indexOf(Profile()) + 1) % sets.size());
			QString problem;
			if(SwitchProfile(next, &problem))
				Notify(next.isEmpty() ? tr("Key set: default") : tr("Key set: %1").arg(next));
			else
				Notify(tr("The key set stays as it is: %1.").arg(problem));
		}
		return; // the mapper was rebuilt: nothing of the old aim to carry over
	}
	settings.mouse.full_speed = aim.GetSettings().full_speed;
	settings.mouse.exponent = aim.GetSettings().exponent;
}

void KbmInput::SaveAimSettings()
{
	if(settings_file.isEmpty())
	{
		Notify(tr("There is no settings file to save to."));
		return;
	}
	QFile in(settings_file);
	QByteArray text;
	if(in.open(QIODevice::ReadOnly))
	{
		text = in.readAll();
		in.close();
	}
	else
		text = kbm::DefaultSettingsText();
	// with a named key set in use, the aim is saved for that set
	const std::string updated = kbm::UpdateAimInSettingsText(text.toStdString(), mapper->Aim().GetSettings(), settings.profile);
	QSaveFile out(settings_file);
	if(out.open(QIODevice::WriteOnly) && out.write(updated.data(), static_cast<qint64>(updated.size())) == static_cast<qint64>(updated.size()) && out.commit())
		Notify(tr("Aim settings saved."));
	else
		Notify(tr("Could not save the aim settings: %1").arg(out.errorString()));
}

void KbmInput::Notify(const QString &text)
{
	qCInfo(chiakiKbm).noquote() << text;
	emit Message(text);
	if(!settings.show_messages || !capture_window || quiet)
		return;
	// No note over another program: when capture ended because this window is no longer
	// in front, a note here would float on top of whatever the person switched to.
	if(!capture_window->isActive())
		return;
	if(!toast)
		toast = new KbmToast();
	toast->ShowOver(capture_window, text, captured);
}

void KbmInput::Tick()
{
	const qint64 now_ns = clock.nsecsElapsed();
	// When the timer catches up after a stall it fires twice in a row. Mouse speed is
	// distance / time, so a near-zero time would read as a huge speed: wait for the next tick.
	// The time that counts for that is the time since the mouse was last measured.
	if(now_ns - last_full_ns < 1000000)
		return;
	// the time handed to the mapper is the time since its last step of any kind; it adds up
	// the keys-only steps in between for the mouse itself
	const double dt = qMax(0.0, static_cast<double>(now_ns - last_tick_ns) / 1e9);
	last_tick_ns = last_full_ns = now_ns;
	Step(dt);
	if(native_mouse && now_ns - last_refresh_ns > 250000000)
	{
		last_refresh_ns = now_ns;
		kbm_mouse_capture_refresh();
	}
}

void KbmInput::StepNow()
{
	// Called when a key, a button or the wheel has just changed something. Waiting for the
	// timer would add up to one tick (4 ms) to every press. This is a step for the keys and
	// buttons alone: the mouse is measured at the timer's steps as before, over the whole
	// time between them, so its speed is not disturbed by when a key happens to be pressed.
	if(!captured || !step_on_input)
		return;
	const qint64 now_ns = clock.nsecsElapsed();
	const double dt = qMax(0.0, static_cast<double>(now_ns - last_tick_ns) / 1e9);
	last_tick_ns = now_ns;
	Step(dt, false);
}

void KbmInput::Step(double dt_s, bool with_aim)
{
	const kbm::PadState state = mapper->Tick(dt_s, static_cast<double>(clock.nsecsElapsed()) / 1e9, with_aim);
	if(state != last_state)
	{
		last_state = state;
		emit StateChanged();
	}
}

ChiakiControllerState KbmInput::GetState() const
{
	return ToChiaki(captured ? last_state : kbm::PadState());
}

KbmCheckResult KbmInput::RunBindingCheck()
{
	KbmCheckResult result;
	if(!settings_problem.isEmpty())
		result.warnings.append(settings_problem);
	for(const std::string &warning : settings.warnings)
		result.warnings.append(QString::fromStdString(warning));

	for(const auto &binding : settings.bindings)
	{
		const QString name = QString::fromStdString(binding.first);
		if(!IsKnownInputName(name))
			result.warnings.append(tr("\"%1\" is not a key name chiaki-ng knows, so it will never do anything").arg(name));

		// a fresh mapper per key: the key is pressed on its own. The check is about which
		// buttons a key presses, so the triggers are not made to travel slowly here.
		kbm::Settings at_once = settings;
		at_once.ramp_ms = 0.0;
		kbm::Mapper m(at_once);
		const bool wheel = name == QLatin1String("wheel_up") || name == QLatin1String("wheel_down");
		if(wheel)
			m.Pulse(binding.first, 1.0);
		else
			m.InputDown(binding.first);
		const kbm::PadState held_state = m.Tick(0.004, 1.0);
		ChiakiControllerState got = ToChiaki(held_state);
		ChiakiControllerState want = ToChiaki(kbm::ExpectedStateFor(binding.second, at_once));
		bool ok = chiaki_controller_state_equals(&got, &want);

		// and it must let go again
		if(wheel)
			m.Tick(0.004, 1.0 + settings.pulse_ms / 1000.0 + 0.05);
		else
			m.InputUp(binding.first);
		ChiakiControllerState after = ToChiaki(m.Tick(0.004, 2.0));
		ChiakiControllerState idle;
		chiaki_controller_state_set_idle(&idle);
		QString note;
		if(!chiaki_controller_state_equals(&after, &idle))
		{
			ok = false;
			note = tr("  (stays pressed after release)");
		}

		const kbm::PadState shown = held_state;
		result.tested++;
		if(!ok)
			result.failed++;
		result.probes.append({ name, binding.second, got, after });
		result.lines.append(QStringLiteral("%1  %2 -> %3%4")
			.arg(ok ? QStringLiteral("ok  ") : QStringLiteral("FAIL"))
			.arg(QStringLiteral("\"%1\"").arg(name), -16)
			.arg(QString::fromStdString(kbm::DescribePadState(shown)), note));
	}
	return result;
}
