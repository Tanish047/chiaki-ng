// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// Built-in keyboard and mouse play (the job the separate ps5_kbm script, the vgamepad
// package and the ViGEmBus driver did on Windows).
//
// KbmInput takes the stream window's key, mouse and wheel events, turns them into a
// controller state with the maths in kbmcore, and hands that state to StreamSession, which
// sends it to the console together with any real controller. Nothing is installed in the
// operating system and no virtual controller is created, so the same code runs on macOS
// (Apple Silicon and Intel) and on Windows.
//
// Settings come from ps5_kbm_settings.toml in the home folder (see KbmInput::SettingsPath).

#ifndef CHIAKI_KBMINPUT_H
#define CHIAKI_KBMINPUT_H

#include "kbmcore.h"

#include <chiaki/controller.h>

#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>
#include <QWindow>

#include <memory>
#include <vector>

class QEvent;
class QKeyEvent;
class QMouseEvent;
class QTimer;
class QWheelEvent;
class KbmToast;

/// One key or button from the settings, pressed on its own.
struct KbmBindingProbe
{
	QString name;                     // as written in the settings file
	std::vector<kbm::Target> targets; // what the settings say it presses
	ChiakiControllerState held;       // what chiaki-ng sends while it is held
	ChiakiControllerState released;   // and after it is let go
};

struct KbmCheckResult
{
	int tested = 0;
	int failed = 0;
	QStringList lines;    // one line per key or button
	QStringList warnings; // key names that can never fire, settings notes
	QVector<KbmBindingProbe> probes; // the states behind the lines, for the mock console check
};

class KbmInput : public QObject
{
	Q_OBJECT

	public:
		explicit KbmInput(QObject *parent = nullptr);
		~KbmInput() override;

		/// CHIAKI_KBM_SETTINGS if set, otherwise ps5_kbm_settings.toml in the home folder.
		static QString SettingsPath();

		/// Reads the settings file, creating it with the defaults when it does not exist.
		/// With a mistake in the file the default keys are used and SettingsProblem() says why.
		void LoadSettings(const QString &path = QString());
		void UseSettings(const kbm::Settings &new_settings);
		const kbm::Settings &GetSettings() const { return settings; }
		QString SettingsFile() const { return settings_file; }
		QString SettingsProblem() const { return settings_problem; }

		bool IsEnabled() const { return settings.enabled; }
		bool IsCaptured() const { return captured; }
		/// True when the operating system reports relative mouse movement (macOS, Windows).
		bool HasNativeMouse() const { return native_mouse; }
		/// Movement is read from the mouse itself, without the system's pointer acceleration.
		bool MouseIsRaw() const;

		/// Give every window event here first. Returns true when the event was used and
		/// must not be handled any further. ui_has_input: a menu or dialog is open, or the
		/// picture is not showing yet.
		bool HandleWindowEvent(QWindow *window, QEvent *event, bool ui_has_input);

		void SetCapture(QWindow *window, bool on);
		void ReleaseCapture() { SetCapture(capture_window, false); }
		/// The window whose events came here last (the stream window), or nullptr.
		QWindow *Window() const { return seen_window; }

		/// What will be sent to the console for the keyboard and mouse right now.
		ChiakiControllerState GetState() const;
		kbm::PadState GetPadState() const { return last_state; }

		/// The settings-file name of a key ("w", "left shift", "f10"), empty when it has none.
		static QString KeyName(const QKeyEvent *event);
		static QString MouseButtonName(Qt::MouseButton button);
		/// Can this name ever arrive from a keyboard or mouse?
		static bool IsKnownInputName(const QString &name);
		static QStringList KnownKeyNames();
		/// Key names by position on the keyboard, from the operating system's own key code.
		/// Used when the active keyboard layout is not Latin (Gujarati, Hindi, Russian ...),
		/// where the key arrives as a character no binding is written in.
		static QString NameFromWindowsVirtualKey(quint32 vk);
		static QString NameFromMacVirtualKey(quint32 vk);
		/// macOS reports Caps Lock once per switch (down when it turns on, up when it turns
		/// off) instead of once per press and release. true = treat each as a short press.
		void SetCapsLockSwitches(bool switches) { caps_lock_switches = switches; }

		/// Presses every key and button from the settings on its own, without a console,
		/// and compares what would be sent with what the settings say.
		KbmCheckResult RunBindingCheck();

		/// Advances the mapping by dt seconds. The timer calls this while captured.
		/// with_aim = false: for the keys and buttons alone (see kbm::Mapper::Tick).
		void Step(double dt_s, bool with_aim = true);
		/// A key, a button or the wheel is worked into the state the moment it arrives
		/// (true, the default) or at the next step only (false: for tests that step the
		/// clock themselves and look at one state per step).
		void SetStepOnInput(bool on) { step_on_input = on; }

		/// The key set in use; empty = the default set.
		QString Profile() const { return QString::fromStdString(settings.profile); }
		/// Changes to another key set from the settings file and remembers the choice there.
		/// Capture stays on. False when the set is not in the file or the file has a mistake.
		bool SwitchProfile(const QString &name, QString *problem = nullptr);
		/// True while the Windows keys (Windows) or the system shortcuts (macOS) are off.
		bool SystemKeysBlocked() const { return system_keys_blocked; }
		/// A laptop touchpad and keys together: what was found or done when capture began
		/// (a KbmTouchpadKeys value from kbmmouse.h; 0 when the system cannot say).
		int TouchpadKeys() const { return touchpad_keys; }
		/// Every key and mouse button that is down now, by its settings-file name.
		QStringList HeldInputs() const;
		/// How long ago the key or click being handled right now was handed to the program.
		/// For timing a press: InputSeen is sent while its event is still being handled.
		qint64 EventAgeNs() const { return clock.nsecsElapsed() - event_ns; }

		// Typing text. The console opens an on-screen keyboard when a game or menu wants
		// text. While it is open and the mouse is captured, the keys type instead of
		// pressing controller buttons: Enter sends, Esc cancels, Backspace deletes.
		void ConsoleKeyboardOpened(const QString &text = QString());
		void ConsoleKeyboardText(const QString &text); // the console's own copy changed
		void ConsoleKeyboardClosed();
		bool IsTyping() const { return typing; }
		QString TypedText() const { return typed; }

	signals:
		void StateChanged();
		void CaptureChanged(bool captured);
		void Message(const QString &text);
		void InputSeen(const QString &name, const QString &does);
		void SettingsChanged();                         // another file, key set or value is in use now
		void SettingsRequested();                       // the settings hotkey (F2)
		void ProfileChanged(const QString &name);
		void ConsoleTextChanged(const QString &text);   // send this as the text typed so far
		void ConsoleTextAccepted();                     // Enter
		void ConsoleTextRejected();                     // Esc

	private:
		bool HandleKey(QWindow *window, QKeyEvent *event);
		bool HandleTypingKey(QWindow *window, QKeyEvent *event);
		void ReleaseHeldKeys();
		void BlockSystemKeys(bool on);
		static void SystemKey(void *user, int right, int down);
		bool HandleMouseButton(QWindow *window, QMouseEvent *event);
		bool HandleMouseMove(QWindow *window, QMouseEvent *event);
		bool HandleWheel(QWheelEvent *event);
		void HandleHotkey(const QString &action);
		void SaveAimSettings();
		void Notify(const QString &text);
		void EndNativeMouse();
		void Tick();
		void StepNow();
		void RebuildMapper();
		QString DescribeTargets(const QString &name) const;
		QString HotkeyLabel(const QString &action) const;
		static void NativeMouseDelta(void *user, double dx, double dy);

		kbm::Settings settings;
		QString settings_file;
		QString settings_problem;
		std::unique_ptr<kbm::Mapper> mapper;
		QHash<QString, QString> hotkey_for_name; // key name -> action
		QHash<quint64, QString> pressed;         // physical key -> name it was pressed as

		bool captured = false;
		bool native_mouse = false;
		bool system_keys_blocked = false;
		bool typing = false;
		bool quiet = false; // no note on the picture for what happens just now
		QString typed;
		QSet<quint64> held_into_typing; // keys that were down as buttons when the console asked for text
		QPointer<QWindow> capture_window;
		QPointer<QWindow> seen_window;
		QTimer *tick_timer = nullptr;
		QElapsedTimer clock;
		qint64 last_tick_ns = 0;      // the last step of any kind
		qint64 last_full_ns = 0;      // the last step that measured the mouse as well
		qint64 last_refresh_ns = 0;
		qint64 capture_start_ns = 0;
		qint64 capture_click_ns = -1; // when a click started capture, to swallow its double click
		qint64 event_ns = 0;          // when the event being handled arrived
		int touchpad_keys = 0;
		bool step_on_input = true;
#ifdef Q_OS_MACOS
		bool caps_lock_switches = true;
#else
		bool caps_lock_switches = false;
#endif
		int wheel_acc = 0;
		kbm::PadState last_state;
		KbmToast *toast = nullptr;
};

/// chiaki --kbm-test (window) and --kbm-check (text report): test the keyboard and mouse
/// mapping without a console. Returns the process exit code.
int KbmRunTest(bool check_only);

#endif // CHIAKI_KBMINPUT_H
