// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// The settings screen for built-in keyboard and mouse play: everything that is in
// ps5_kbm_settings.toml, with the key sets for different games, without a text editor.
//
// It opens with the settings hotkey (F2) during a stream, with "chiaki --kbm-settings", and
// from the keyboard and mouse tester. Save writes the whole file again from what the screen
// shows (kbm::WriteSettingsText); the file as it was before is kept next to it as a .bak.

#ifndef CHIAKI_KBMSETTINGSDIALOG_H
#define CHIAKI_KBMSETTINGSDIALOG_H

#include "kbmcore.h"

#include <QDialog>
#include <QString>
#include <QStringList>

#include <vector>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QTableWidget;
class KbmInput;

/// Text for people: "left stick up" for ls_up, and so on.
QString KbmTargetLabel(kbm::Target target);
QString KbmHotkeyLabel(const QString &action);

class KbmSettingsDialog : public QDialog
{
	Q_OBJECT

	public:
		explicit KbmSettingsDialog(const QString &settings_file, QWidget *parent = nullptr);

		QString SettingsFile() const { return file_path; }
		/// The file as Save would write it now.
		QString Text();
		/// Writes the file. On failure returns false and *error says why.
		bool Save(QString *error = nullptr);

		// the key sets
		QStringList SetNames() const;            // "default" first
		QString CurrentSet() const;
		void SelectSet(const QString &name);
		/// A new set with the keys and values of the one shown. False when the name is not
		/// allowed or already taken.
		bool AddSet(const QString &name);
		bool RemoveCurrentSet();                 // the default set cannot be removed

		// the keys of the set shown
		void SetBinding(const QString &input, const std::vector<kbm::Target> &targets); // no targets = remove
		std::vector<kbm::Target> Binding(const QString &input) const;
		void SetHotkey(const QString &action, const QStringList &keys);
		/// Gives the action this one key and takes the key away from any other action.
		void MoveHotkey(const QString &action, const QString &key);
		/// The action a key is the hotkey for, or empty.
		QString HotkeyOn(const QString &input) const;
		/// The key sets in which a key presses a button.
		QStringList SetsBinding(const QString &input) const;
		/// What the screen shows for the set in view, values included.
		kbm::Settings CurrentSettings();
		void RestoreDefaults();                  // the set in view goes back to the built-in values

	public slots:
		void accept() override;

	private:
		void BuildUi();
		void LoadFile();
		void ShowSet(int index);                 // model -> widgets
		void StoreSet();                         // widgets -> model
		void RefreshKeys();
		void RefreshHotkeys();
		void RefreshSetBox();
		QString SelectedInput() const;
		void AddKey();
		void ChangeKey();
		void ChangeTargets();
		void RemoveKey();
		void ChangeHotkey();
		void ClearHotkey();
		void NewSet();
		bool FreeForBinding(const QString &input);

		QString file_path;
		QString file_note;                       // a mistake found in the file, shown at the top
		bool file_had_mistake = false;
		std::vector<kbm::NamedSettings> sets;    // sets[0] = the default set
		int current = 0;

		QLabel *note_label = nullptr;
		QComboBox *set_box = nullptr;
		QTableWidget *keys_table = nullptr;
		QTableWidget *hotkeys_table = nullptr;
		QDoubleSpinBox *full_speed = nullptr, *exponent = nullptr, *anti_deadzone = nullptr, *smoothing_ms = nullptr,
			*stop_ms = nullptr, *y_scale = nullptr, *noise_floor = nullptr, *walk_scale = nullptr, *soft_scale = nullptr,
			*ramp_ms = nullptr, *pulse_ms = nullptr, *swipe_ms = nullptr, *min_press_ms = nullptr, *tick_hz = nullptr;
		QCheckBox *invert_y = nullptr, *raw = nullptr, *enabled = nullptr, *click_to_capture = nullptr,
			*show_messages = nullptr, *block_system_keys = nullptr, *console_typing = nullptr,
			*touchpad_with_keys = nullptr;
};

/// Asks for one key, mouse button or wheel direction. The name is empty when cancelled.
class KbmKeyCaptureDialog : public QDialog
{
	Q_OBJECT

	public:
		explicit KbmKeyCaptureDialog(const QString &purpose, QWidget *parent = nullptr);
		QString Name() const { return name; }

	protected:
		bool event(QEvent *event) override;
		void keyPressEvent(QKeyEvent *event) override;
		void mousePressEvent(QMouseEvent *event) override;
		void wheelEvent(QWheelEvent *event) override;

	private:
		void Take(const QString &input);
		QString name;
		QComboBox *list = nullptr;
};

/// Opens the settings screen for this KbmInput's file and loads the file again after Save.
void KbmOpenSettings(KbmInput *kbm, QWidget *parent = nullptr);
/// "chiaki --kbm-settings": the settings screen as the whole program.
int KbmRunSettings();

#endif // CHIAKI_KBMSETTINGSDIALOG_H
