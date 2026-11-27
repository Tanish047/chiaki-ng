// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "kbmsettingsdialog.h"
#include "kbminput.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPointer>
#include <QPushButton>
#include <QSaveFile>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QWindow>

#include <algorithm>

namespace
{

const char *const MOUSE_INPUTS[] = { "mouse_left", "mouse_middle", "mouse_right", "mouse_x1", "mouse_x2", "wheel_up", "wheel_down" };

QDoubleSpinBox *Spin(const char *name, double min, double max, double step, int decimals, const QString &suffix = QString())
{
	auto *box = new QDoubleSpinBox;
	box->setObjectName(QString::fromLatin1(name));
	box->setRange(min, max);
	box->setSingleStep(step);
	box->setDecimals(decimals);
	box->setSuffix(suffix);
	return box;
}

// A box can show a value only rounded to its decimals and inside its range. A value from a
// hand-written file that does not fit must not be changed just because the screen was opened
// and saved: it is put back exactly as it was, unless the box was changed.
void Show(QDoubleSpinBox *box, double value)
{
	box->setValue(value);
	box->setProperty("kbmExact", value);
	box->setProperty("kbmShown", box->value());
}

double Take(const QDoubleSpinBox *box)
{
	const QVariant shown = box->property("kbmShown");
	if(shown.isValid() && box->value() == shown.toDouble())
		return box->property("kbmExact").toDouble();
	return box->value();
}

QString DescribeTargets(const std::vector<kbm::Target> &targets)
{
	QStringList parts;
	for(kbm::Target target : targets)
		parts.append(KbmTargetLabel(target));
	return parts.join(QStringLiteral(" + "));
}

// A list of everything a key can do, with a tick box each.
bool ChooseTargets(QWidget *parent, const QString &input, std::vector<kbm::Target> *targets)
{
	QDialog dialog(parent);
	dialog.setWindowTitle(QObject::tr("What \"%1\" does").arg(input));
	auto *layout = new QVBoxLayout(&dialog);
	layout->addWidget(new QLabel(QObject::tr("Tick what \"%1\" presses. More than one is allowed.").arg(input)));
	auto *list = new QListWidget;
	list->setObjectName(QStringLiteral("kbmTargetList"));
	for(int i = 0; i < static_cast<int>(kbm::Target::Count); i++)
	{
		const kbm::Target target = static_cast<kbm::Target>(i);
		auto *item = new QListWidgetItem(KbmTargetLabel(target), list);
		item->setData(Qt::UserRole, i);
		item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
		item->setCheckState(std::find(targets->begin(), targets->end(), target) != targets->end() ? Qt::Checked : Qt::Unchecked);
	}
	layout->addWidget(list);
	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
	QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
	QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	layout->addWidget(buttons);
	dialog.resize(420, 560);
	if(dialog.exec() != QDialog::Accepted)
		return false;
	targets->clear();
	for(int row = 0; row < list->count(); row++)
	{
		if(list->item(row)->checkState() == Qt::Checked)
			targets->push_back(static_cast<kbm::Target>(list->item(row)->data(Qt::UserRole).toInt()));
	}
	return true;
}

} // namespace

QString KbmTargetLabel(kbm::Target target)
{
	switch(target)
	{
		case kbm::Target::Cross: return QObject::tr("Cross");
		case kbm::Target::Circle: return QObject::tr("Circle");
		case kbm::Target::Square: return QObject::tr("Square");
		case kbm::Target::Triangle: return QObject::tr("Triangle");
		case kbm::Target::L1: return QObject::tr("L1");
		case kbm::Target::R1: return QObject::tr("R1");
		case kbm::Target::L2: return QObject::tr("L2");
		case kbm::Target::R2: return QObject::tr("R2");
		case kbm::Target::L3: return QObject::tr("L3 (left stick click)");
		case kbm::Target::R3: return QObject::tr("R3 (right stick click)");
		case kbm::Target::Share: return QObject::tr("Create");
		case kbm::Target::Options: return QObject::tr("Options");
		case kbm::Target::PS: return QObject::tr("PS button");
		case kbm::Target::Touchpad: return QObject::tr("touchpad press");
		case kbm::Target::DpadUp: return QObject::tr("D-pad up");
		case kbm::Target::DpadDown: return QObject::tr("D-pad down");
		case kbm::Target::DpadLeft: return QObject::tr("D-pad left");
		case kbm::Target::DpadRight: return QObject::tr("D-pad right");
		case kbm::Target::LsUp: return QObject::tr("left stick up");
		case kbm::Target::LsDown: return QObject::tr("left stick down");
		case kbm::Target::LsLeft: return QObject::tr("left stick left");
		case kbm::Target::LsRight: return QObject::tr("left stick right");
		case kbm::Target::RsUp: return QObject::tr("right stick up");
		case kbm::Target::RsDown: return QObject::tr("right stick down");
		case kbm::Target::RsLeft: return QObject::tr("right stick left");
		case kbm::Target::RsRight: return QObject::tr("right stick right");
		case kbm::Target::Walk: return QObject::tr("walk (left stick part way, while held)");
		case kbm::Target::Soft: return QObject::tr("soft triggers (L2 / R2 part way, while held)");
		case kbm::Target::SwipeUp: return QObject::tr("touchpad swipe up");
		case kbm::Target::SwipeDown: return QObject::tr("touchpad swipe down");
		case kbm::Target::SwipeLeft: return QObject::tr("touchpad swipe left");
		case kbm::Target::SwipeRight: return QObject::tr("touchpad swipe right");
		default: return QString::fromLatin1(kbm::TargetName(target));
	}
}

QString KbmHotkeyLabel(const QString &action)
{
	if(action == QLatin1String("toggle_capture")) return QObject::tr("Capture or release the mouse");
	if(action == QLatin1String("speed_down")) return QObject::tr("Aim slower");
	if(action == QLatin1String("speed_up")) return QObject::tr("Aim faster");
	if(action == QLatin1String("curve_down")) return QObject::tr("Aim curve down");
	if(action == QLatin1String("curve_up")) return QObject::tr("Aim curve up");
	if(action == QLatin1String("save_settings")) return QObject::tr("Save the aim settings");
	if(action == QLatin1String("next_profile")) return QObject::tr("Next key set");
	if(action == QLatin1String("settings")) return QObject::tr("Open this settings screen");
	return action;
}

// --------------------------------------------------------------------------
// One key, mouse button or wheel direction
// --------------------------------------------------------------------------
KbmKeyCaptureDialog::KbmKeyCaptureDialog(const QString &purpose, QWidget *parent) : QDialog(parent)
{
	setWindowTitle(tr("Press a key"));
	setFocusPolicy(Qt::StrongFocus);
	auto *layout = new QVBoxLayout(this);
	auto *label = new QLabel(tr("%1\n\nPress the key, click the mouse button or turn the wheel now.\nEsc cancels. For Esc itself, or a key this keyboard does not have, use the list.").arg(purpose));
	label->setWordWrap(true);
	label->setAttribute(Qt::WA_TransparentForMouseEvents);
	layout->addWidget(label);
	auto *row = new QHBoxLayout;
	list = new QComboBox;
	list->setObjectName(QStringLiteral("kbmKeyList"));
	list->setFocusPolicy(Qt::NoFocus); // the keyboard belongs to the key being asked for
	QStringList names = KbmInput::KnownKeyNames();
	for(const char *mouse : MOUSE_INPUTS)
	{
		if(!names.contains(QString::fromLatin1(mouse)))
			names.append(QString::fromLatin1(mouse));
	}
	names.sort();
	list->addItems(names);
	list->setCurrentIndex(qMax(0, names.indexOf(QStringLiteral("escape"))));
	auto *use = new QPushButton(tr("Use the one in the list"));
	use->setObjectName(QStringLiteral("kbmKeyListUse"));
	use->setFocusPolicy(Qt::NoFocus);
	use->setAutoDefault(false);
	connect(use, &QPushButton::clicked, this, [this]() { Take(list->currentText()); });
	row->addWidget(list, 1);
	row->addWidget(use);
	layout->addLayout(row);
	resize(460, 190);
	setFocus();
}

void KbmKeyCaptureDialog::Take(const QString &input)
{
	if(input.isEmpty())
		return;
	name = input;
	accept();
}

bool KbmKeyCaptureDialog::event(QEvent *e)
{
	// Tab would move the focus before it could be offered as a key
	if(e->type() == QEvent::KeyPress)
	{
		auto *key = static_cast<QKeyEvent *>(e);
		if(key->key() == Qt::Key_Tab || key->key() == Qt::Key_Backtab)
		{
			keyPressEvent(key);
			return true;
		}
	}
	return QDialog::event(e);
}

void KbmKeyCaptureDialog::keyPressEvent(QKeyEvent *event)
{
	if(event->isAutoRepeat())
		return;
	if(event->key() == Qt::Key_Escape)
	{
		reject();
		return;
	}
	Take(KbmInput::KeyName(event));
}

void KbmKeyCaptureDialog::mousePressEvent(QMouseEvent *event)
{
	Take(KbmInput::MouseButtonName(event->button()));
}

void KbmKeyCaptureDialog::wheelEvent(QWheelEvent *event)
{
	const int dy = event->angleDelta().y();
	if(dy != 0)
		Take(dy > 0 ? QStringLiteral("wheel_up") : QStringLiteral("wheel_down"));
}

// --------------------------------------------------------------------------
// The settings screen
// --------------------------------------------------------------------------
KbmSettingsDialog::KbmSettingsDialog(const QString &settings_file, QWidget *parent) : QDialog(parent), file_path(settings_file)
{
	setWindowTitle(tr("Keyboard and mouse settings"));
	LoadFile();
	BuildUi();
	RefreshSetBox();
	ShowSet(current);
	RefreshHotkeys();
	resize(760, 640);
}

void KbmSettingsDialog::LoadFile()
{
	sets.clear();
	current = 0;
	file_note.clear();
	file_had_mistake = false;
	std::string text;
	QFile file(file_path);
	if(file.open(QIODevice::ReadOnly))
	{
		text = file.readAll().toStdString();
		file.close();
	}
	else
		text = kbm::DefaultSettingsText();

	const std::string default_set;
	kbm::NamedSettings base;
	std::string error;
	if(!kbm::ParseSettings(text, &base.settings, &error, &default_set))
	{
		file_note = tr("The settings file has a mistake (%1). This screen starts from the built-in keys. Saving writes a new file; the old one is kept next to it with .mistake.bak at the end.")
			.arg(QString::fromStdString(error));
		file_had_mistake = true;
		base.settings = kbm::DefaultSettings();
		sets.push_back(base);
		return;
	}
	sets.push_back(base);
	for(const std::string &name : base.settings.profiles)
	{
		kbm::NamedSettings set;
		set.name = name;
		if(kbm::ParseSettings(text, &set.settings, &error, &name))
			sets.push_back(set);
		else
			file_note = tr("The key set \"%1\" has a mistake (%2) and is left out here.").arg(QString::fromStdString(name), QString::fromStdString(error));
	}
	// start on the set that is in use
	kbm::Settings in_use;
	if(kbm::ParseSettings(text, &in_use, &error))
	{
		for(size_t i = 1; i < sets.size(); i++)
		{
			if(sets[i].name == in_use.profile)
				current = static_cast<int>(i);
		}
	}
}

void KbmSettingsDialog::BuildUi()
{
	auto *layout = new QVBoxLayout(this);

	note_label = new QLabel(file_note);
	note_label->setObjectName(QStringLiteral("kbmFileNote"));
	note_label->setWordWrap(true);
	note_label->setVisible(!file_note.isEmpty());
	layout->addWidget(note_label);

	// key sets
	auto *set_row = new QHBoxLayout;
	set_row->addWidget(new QLabel(tr("Key set:")));
	set_box = new QComboBox;
	set_box->setObjectName(QStringLiteral("kbmSetBox"));
	set_box->setMinimumWidth(180);
	connect(set_box, QOverload<int>::of(&QComboBox::activated), this, [this](int index) {
		if(index == current || index < 0 || index >= static_cast<int>(sets.size()))
			return;
		StoreSet();
		current = index;
		ShowSet(current);
	});
	set_row->addWidget(set_box);
	auto *new_set = new QPushButton(tr("New key set..."));
	new_set->setObjectName(QStringLiteral("kbmNewSet"));
	connect(new_set, &QPushButton::clicked, this, [this]() { NewSet(); });
	set_row->addWidget(new_set);
	auto *remove_set = new QPushButton(tr("Remove this key set"));
	remove_set->setObjectName(QStringLiteral("kbmRemoveSet"));
	connect(remove_set, &QPushButton::clicked, this, [this]() {
		if(current == 0)
		{
			QMessageBox::information(this, windowTitle(), tr("The default key set cannot be removed."));
			return;
		}
		if(QMessageBox::question(this, windowTitle(), tr("Remove the key set \"%1\"?").arg(CurrentSet())) == QMessageBox::Yes)
			RemoveCurrentSet();
	});
	set_row->addWidget(remove_set);
	set_row->addStretch(1);
	layout->addLayout(set_row);
	auto *set_hint = new QLabel(tr("One key set per game. The set shown here is the one in use after Save. While playing, the \"Next key set\" key switches between them."));
	set_hint->setWordWrap(true);
	layout->addWidget(set_hint);

	auto *tabs = new QTabWidget;
	tabs->setObjectName(QStringLiteral("kbmTabs"));
	layout->addWidget(tabs, 1);

	// --- keys
	auto *keys_page = new QWidget;
	auto *keys_layout = new QHBoxLayout(keys_page);
	keys_table = new QTableWidget(0, 2);
	keys_table->setObjectName(QStringLiteral("kbmKeysTable"));
	keys_table->setHorizontalHeaderLabels({ tr("Key or button"), tr("Does") });
	keys_table->horizontalHeader()->setStretchLastSection(true);
	keys_table->setColumnWidth(0, 170);
	keys_table->verticalHeader()->hide();
	keys_table->setSelectionBehavior(QAbstractItemView::SelectRows);
	keys_table->setSelectionMode(QAbstractItemView::SingleSelection);
	keys_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
	connect(keys_table, &QTableWidget::cellDoubleClicked, this, [this](int, int) { ChangeTargets(); });
	keys_layout->addWidget(keys_table, 1);
	auto *key_buttons = new QVBoxLayout;
	const struct { const char *name; QString text; void (KbmSettingsDialog::*slot)(); } key_actions[] = {
		{ "kbmAddKey", tr("Add a key..."), &KbmSettingsDialog::AddKey },
		{ "kbmChangeKey", tr("Use another key..."), &KbmSettingsDialog::ChangeKey },
		{ "kbmChangeTargets", tr("Change what it does..."), &KbmSettingsDialog::ChangeTargets },
		{ "kbmRemoveKey", tr("Remove"), &KbmSettingsDialog::RemoveKey },
	};
	for(const auto &action : key_actions)
	{
		auto *button = new QPushButton(action.text);
		button->setObjectName(QString::fromLatin1(action.name));
		connect(button, &QPushButton::clicked, this, action.slot);
		key_buttons->addWidget(button);
	}
	key_buttons->addStretch(1);
	keys_layout->addLayout(key_buttons);
	tabs->addTab(keys_page, tr("Keys"));

	// --- mouse
	auto *mouse_page = new QWidget;
	auto *mouse_form = new QFormLayout(mouse_page);
	full_speed = Spin("full_speed", 100, 50000, 100, 0);
	exponent = Spin("exponent", 0.05, 4.0, 0.05, 2);
	anti_deadzone = Spin("anti_deadzone", 0.0, 0.95, 0.01, 2);
	smoothing_ms = Spin("smoothing_ms", 0, 200, 1, 0, tr(" ms"));
	stop_ms = Spin("stop_ms", 0, 500, 1, 0, tr(" ms"));
	y_scale = Spin("y_scale", 0.1, 5.0, 0.05, 2);
	noise_floor = Spin("noise_floor", 0, 1000, 1, 0);
	invert_y = new QCheckBox(tr("Mouse up looks down"));
	invert_y->setObjectName(QStringLiteral("invert_y"));
	raw = new QCheckBox(tr("Mac: read the mouse without pointer acceleration when the system allows"));
	raw->setObjectName(QStringLiteral("raw"));
	mouse_form->addRow(tr("Mouse speed for a full stick push (lower = faster aim)"), full_speed);
	mouse_form->addRow(tr("Curve (below 1 boosts slow movement)"), exponent);
	mouse_form->addRow(tr("Jump past the game's stick dead zone"), anti_deadzone);
	mouse_form->addRow(tr("Smoothing"), smoothing_ms);
	mouse_form->addRow(tr("Camera stops this soon after the mouse stops"), stop_ms);
	mouse_form->addRow(tr("Up and down speed compared with left and right"), y_scale);
	mouse_form->addRow(tr("Movement ignored as jitter (counts per second)"), noise_floor);
	mouse_form->addRow(invert_y);
	mouse_form->addRow(raw);
	tabs->addTab(mouse_page, tr("Mouse"));

	// --- sticks, triggers, touchpad
	auto *more_page = new QWidget;
	auto *more_form = new QFormLayout(more_page);
	walk_scale = Spin("walk_scale", 0.0, 1.0, 0.05, 2);
	soft_scale = Spin("soft_scale", 0.0, 1.0, 0.05, 2);
	ramp_ms = Spin("ramp_ms", 0, 2000, 10, 0, tr(" ms"));
	pulse_ms = Spin("pulse_ms", 10, 1000, 5, 0, tr(" ms"));
	swipe_ms = Spin("swipe_ms", 40, 1000, 10, 0, tr(" ms"));
	more_form->addRow(tr("Left stick amount while the walk key is held"), walk_scale);
	more_form->addRow(tr("L2 / R2 amount while the soft-trigger key is held"), soft_scale);
	more_form->addRow(tr("Time a trigger takes to press fully (0 = at once; 150 to 300 for driving)"), ramp_ms);
	more_form->addRow(tr("How long one mouse-wheel notch holds its button"), pulse_ms);
	more_form->addRow(tr("How long a touchpad swipe lasts"), swipe_ms);
	tabs->addTab(more_page, tr("Sticks, triggers, touchpad"));

	// --- general (the same for every key set)
	auto *general_page = new QWidget;
	auto *general_layout = new QVBoxLayout(general_page);
	general_layout->addWidget(new QLabel(tr("These are the same for every key set.")));
	auto *general_form = new QFormLayout;
	enabled = new QCheckBox(tr("Built-in keyboard and mouse play is on"));
	enabled->setObjectName(QStringLiteral("enabled"));
	click_to_capture = new QCheckBox(tr("Clicking the game picture captures the mouse and keyboard"));
	click_to_capture->setObjectName(QStringLiteral("click_to_capture"));
	show_messages = new QCheckBox(tr("Show short notes on the picture"));
	show_messages->setObjectName(QStringLiteral("show_messages"));
	block_system_keys = new QCheckBox(tr("While playing, keep the Windows key (Windows) and Mission Control shortcuts (Mac) from interrupting"));
	block_system_keys->setObjectName(QStringLiteral("block_system_keys"));
	console_typing = new QCheckBox(tr("Type into the console's on-screen keyboard (ask the console to report it; not tried with a console yet)"));
	console_typing->setObjectName(QStringLiteral("console_typing"));
	touchpad_with_keys = new QCheckBox(tr("Laptop touchpad on Windows: let its taps through while keys are held (changes Windows' touchpad sensitivity while playing, and puts it back)"));
	touchpad_with_keys->setObjectName(QStringLiteral("touchpad_with_keys"));
	min_press_ms = Spin("min_press_ms", 0, 500, 5, 0, tr(" ms"));
	tick_hz = Spin("tick_hz", 30, 1000, 10, 0, tr(" times a second"));
	general_form->addRow(enabled);
	general_form->addRow(click_to_capture);
	general_form->addRow(show_messages);
	general_form->addRow(block_system_keys);
	general_form->addRow(console_typing);
	general_form->addRow(touchpad_with_keys);
	general_form->addRow(tr("Shortest key press sent (0 = as pressed)"), min_press_ms);
	general_form->addRow(tr("Controller state refreshed"), tick_hz);
	general_layout->addLayout(general_form);
	general_layout->addWidget(new QLabel(tr("Keys that work while playing:")));
	auto *hotkey_row = new QHBoxLayout;
	hotkeys_table = new QTableWidget(0, 2);
	hotkeys_table->setObjectName(QStringLiteral("kbmHotkeysTable"));
	hotkeys_table->setHorizontalHeaderLabels({ tr("Action"), tr("Key") });
	hotkeys_table->horizontalHeader()->setStretchLastSection(true);
	hotkeys_table->setColumnWidth(0, 260);
	hotkeys_table->verticalHeader()->hide();
	hotkeys_table->setSelectionBehavior(QAbstractItemView::SelectRows);
	hotkeys_table->setSelectionMode(QAbstractItemView::SingleSelection);
	hotkeys_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
	connect(hotkeys_table, &QTableWidget::cellDoubleClicked, this, [this](int, int) { ChangeHotkey(); });
	hotkey_row->addWidget(hotkeys_table, 1);
	auto *hotkey_buttons = new QVBoxLayout;
	auto *change_hotkey = new QPushButton(tr("Use another key..."));
	change_hotkey->setObjectName(QStringLiteral("kbmChangeHotkey"));
	connect(change_hotkey, &QPushButton::clicked, this, [this]() { ChangeHotkey(); });
	auto *clear_hotkey = new QPushButton(tr("No key"));
	clear_hotkey->setObjectName(QStringLiteral("kbmClearHotkey"));
	connect(clear_hotkey, &QPushButton::clicked, this, [this]() { ClearHotkey(); });
	hotkey_buttons->addWidget(change_hotkey);
	hotkey_buttons->addWidget(clear_hotkey);
	hotkey_buttons->addStretch(1);
	hotkey_row->addLayout(hotkey_buttons);
	general_layout->addLayout(hotkey_row, 1);
	tabs->addTab(general_page, tr("General"));

	// --- bottom
	auto *file_label = new QLabel(tr("File: %1").arg(file_path));
	file_label->setWordWrap(true);
	file_label->setTextInteractionFlags(Qt::TextSelectableByMouse);
	layout->addWidget(file_label);
	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel | QDialogButtonBox::RestoreDefaults);
	buttons->setObjectName(QStringLiteral("kbmButtons"));
	connect(buttons, &QDialogButtonBox::accepted, this, &KbmSettingsDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, this, &KbmSettingsDialog::reject);
	connect(buttons->button(QDialogButtonBox::RestoreDefaults), &QPushButton::clicked, this, [this]() {
		if(QMessageBox::question(this, windowTitle(), tr("Put the key set \"%1\" back to the built-in keys and values?").arg(CurrentSet())) == QMessageBox::Yes)
			RestoreDefaults();
	});
	layout->addWidget(buttons);
}

QStringList KbmSettingsDialog::SetNames() const
{
	QStringList names { QStringLiteral("default") };
	for(size_t i = 1; i < sets.size(); i++)
		names.append(QString::fromStdString(sets[i].name));
	return names;
}

QString KbmSettingsDialog::CurrentSet() const
{
	return current == 0 ? QStringLiteral("default") : QString::fromStdString(sets[static_cast<size_t>(current)].name);
}

void KbmSettingsDialog::RefreshSetBox()
{
	set_box->clear();
	set_box->addItems(SetNames());
	set_box->setCurrentIndex(current);
}

void KbmSettingsDialog::SelectSet(const QString &name)
{
	const int index = SetNames().indexOf(name);
	if(index < 0 || index == current)
		return;
	StoreSet();
	current = index;
	set_box->setCurrentIndex(current);
	ShowSet(current);
}

bool KbmSettingsDialog::AddSet(const QString &name)
{
	const std::string wanted = name.trimmed().toLower().toStdString();
	if(!kbm::IsValidProfileName(wanted) || wanted == "default" || SetNames().contains(QString::fromStdString(wanted)))
		return false;
	StoreSet();
	kbm::NamedSettings set = sets[static_cast<size_t>(current)];
	set.name = wanted;
	sets.push_back(set);
	// the default set first, the others by name: the order they have in the file
	std::sort(sets.begin() + 1, sets.end(), [](const kbm::NamedSettings &a, const kbm::NamedSettings &b) { return a.name < b.name; });
	for(size_t i = 1; i < sets.size(); i++)
	{
		if(sets[i].name == wanted)
			current = static_cast<int>(i);
	}
	RefreshSetBox();
	ShowSet(current);
	return true;
}

bool KbmSettingsDialog::RemoveCurrentSet()
{
	if(current == 0)
		return false;
	StoreSet(); // what was changed on the General page belongs to the whole file and stays
	sets.erase(sets.begin() + current);
	current = 0;
	RefreshSetBox();
	ShowSet(current);
	return true;
}

void KbmSettingsDialog::NewSet()
{
	bool ok = false;
	const QString name = QInputDialog::getText(this, windowTitle(),
		tr("Name of the new key set (lower-case letters, digits, - and _), for example the game's name.\nIt starts as a copy of \"%1\".").arg(CurrentSet()),
		QLineEdit::Normal, QString(), &ok);
	if(!ok)
		return;
	if(!AddSet(name))
		QMessageBox::information(this, windowTitle(), tr("\"%1\" cannot be used: a name needs 1 to 24 lower-case letters, digits, - or _, and must not be taken already.").arg(name.trimmed()));
}

void KbmSettingsDialog::ShowSet(int index)
{
	const kbm::Settings &s = sets[static_cast<size_t>(index)].settings;
	Show(full_speed, s.mouse.full_speed);
	Show(exponent, s.mouse.exponent);
	Show(anti_deadzone, s.mouse.anti_deadzone);
	Show(smoothing_ms, s.mouse.smoothing_ms);
	Show(stop_ms, s.mouse.stop_ms);
	Show(y_scale, s.mouse.y_scale);
	Show(noise_floor, s.mouse.noise_floor);
	invert_y->setChecked(s.mouse.invert_y);
	raw->setChecked(s.mouse.raw);
	Show(walk_scale, s.walk_scale);
	Show(soft_scale, s.soft_scale);
	Show(ramp_ms, s.ramp_ms);
	Show(pulse_ms, s.pulse_ms);
	Show(swipe_ms, s.swipe_ms);
	// the general page always shows the default set's values: they belong to the whole file
	const kbm::Settings &general = sets[0].settings;
	enabled->setChecked(general.enabled);
	click_to_capture->setChecked(general.click_to_capture);
	show_messages->setChecked(general.show_messages);
	block_system_keys->setChecked(general.block_system_keys);
	console_typing->setChecked(general.console_typing);
	touchpad_with_keys->setChecked(general.touchpad_with_keys);
	Show(min_press_ms, general.min_press_ms);
	Show(tick_hz, general.tick_hz);
	RefreshKeys();
}

void KbmSettingsDialog::StoreSet()
{
	kbm::Settings &s = sets[static_cast<size_t>(current)].settings;
	s.mouse.full_speed = Take(full_speed);
	s.mouse.exponent = Take(exponent);
	s.mouse.anti_deadzone = Take(anti_deadzone);
	s.mouse.smoothing_ms = Take(smoothing_ms);
	s.mouse.stop_ms = Take(stop_ms);
	s.mouse.y_scale = Take(y_scale);
	s.mouse.noise_floor = Take(noise_floor);
	s.mouse.invert_y = invert_y->isChecked();
	s.mouse.raw = raw->isChecked();
	s.walk_scale = Take(walk_scale);
	s.soft_scale = Take(soft_scale);
	s.ramp_ms = Take(ramp_ms);
	s.pulse_ms = Take(pulse_ms);
	s.swipe_ms = Take(swipe_ms);
	kbm::Settings &general = sets[0].settings;
	general.enabled = enabled->isChecked();
	general.click_to_capture = click_to_capture->isChecked();
	general.show_messages = show_messages->isChecked();
	general.block_system_keys = block_system_keys->isChecked();
	general.console_typing = console_typing->isChecked();
	general.touchpad_with_keys = touchpad_with_keys->isChecked();
	general.min_press_ms = Take(min_press_ms);
	general.tick_hz = qRound(Take(tick_hz));
}

kbm::Settings KbmSettingsDialog::CurrentSettings()
{
	StoreSet();
	kbm::Settings s = sets[static_cast<size_t>(current)].settings;
	// what the file gives every set
	const kbm::Settings &general = sets[0].settings;
	s.enabled = general.enabled;
	s.click_to_capture = general.click_to_capture;
	s.show_messages = general.show_messages;
	s.block_system_keys = general.block_system_keys;
	s.console_typing = general.console_typing;
	s.touchpad_with_keys = general.touchpad_with_keys;
	s.min_press_ms = general.min_press_ms;
	s.tick_hz = general.tick_hz;
	s.hotkeys = general.hotkeys;
	return s;
}

void KbmSettingsDialog::RestoreDefaults()
{
	StoreSet(); // the General page is not part of this: its changes stay
	const kbm::Settings defaults = kbm::DefaultSettings();
	kbm::Settings &s = sets[static_cast<size_t>(current)].settings;
	s.mouse = defaults.mouse;
	s.walk_scale = defaults.walk_scale;
	s.soft_scale = defaults.soft_scale;
	s.ramp_ms = defaults.ramp_ms;
	s.pulse_ms = defaults.pulse_ms;
	s.swipe_ms = defaults.swipe_ms;
	s.bindings = defaults.bindings;
	ShowSet(current);
}

void KbmSettingsDialog::RefreshKeys()
{
	const QString selected = SelectedInput();
	const auto &bindings = sets[static_cast<size_t>(current)].settings.bindings;
	keys_table->setRowCount(static_cast<int>(bindings.size()));
	int row = 0;
	for(const auto &binding : bindings)
	{
		const QString input = QString::fromStdString(binding.first);
		auto *key_item = new QTableWidgetItem(input);
		if(!KbmInput::IsKnownInputName(input))
			key_item->setToolTip(tr("This is not a key name chiaki-ng knows, so it will never do anything."));
		keys_table->setItem(row, 0, key_item);
		keys_table->setItem(row, 1, new QTableWidgetItem(DescribeTargets(binding.second)));
		if(input == selected)
			keys_table->selectRow(row);
		row++;
	}
}

void KbmSettingsDialog::RefreshHotkeys()
{
	const std::vector<std::string> actions = kbm::AllHotkeyActions();
	const int selected = hotkeys_table->currentRow();
	hotkeys_table->setRowCount(static_cast<int>(actions.size()));
	for(size_t i = 0; i < actions.size(); i++)
	{
		const QString action = QString::fromStdString(actions[i]);
		auto *item = new QTableWidgetItem(KbmHotkeyLabel(action));
		item->setData(Qt::UserRole, action);
		hotkeys_table->setItem(static_cast<int>(i), 0, item);
		QStringList keys;
		auto found = sets[0].settings.hotkeys.find(actions[i]);
		if(found != sets[0].settings.hotkeys.end())
		{
			for(const std::string &key : found->second)
				keys.append(QString::fromStdString(key));
		}
		hotkeys_table->setItem(static_cast<int>(i), 1, new QTableWidgetItem(keys.isEmpty() ? tr("(no key)") : keys.join(QStringLiteral(", "))));
	}
	if(selected >= 0)
		hotkeys_table->selectRow(selected);
}

QString KbmSettingsDialog::SelectedInput() const
{
	const int row = keys_table ? keys_table->currentRow() : -1;
	return row >= 0 && keys_table->item(row, 0) ? keys_table->item(row, 0)->text() : QString();
}

void KbmSettingsDialog::SetBinding(const QString &input, const std::vector<kbm::Target> &targets)
{
	const std::string name = kbm::NormaliseInputName(input.toStdString());
	if(name.empty())
		return;
	auto &bindings = sets[static_cast<size_t>(current)].settings.bindings;
	if(targets.empty())
		bindings.erase(name);
	else
		bindings[name] = targets;
	RefreshKeys();
	for(int row = 0; row < keys_table->rowCount(); row++)
	{
		if(keys_table->item(row, 0)->text() == QString::fromStdString(name))
			keys_table->selectRow(row);
	}
}

std::vector<kbm::Target> KbmSettingsDialog::Binding(const QString &input) const
{
	const auto &bindings = sets[static_cast<size_t>(current)].settings.bindings;
	auto found = bindings.find(kbm::NormaliseInputName(input.toStdString()));
	return found == bindings.end() ? std::vector<kbm::Target>() : found->second;
}

void KbmSettingsDialog::SetHotkey(const QString &action, const QStringList &keys)
{
	std::vector<std::string> names;
	for(const QString &key : keys)
	{
		const std::string name = kbm::NormaliseInputName(key.toStdString());
		if(!name.empty())
			names.push_back(name);
	}
	sets[0].settings.hotkeys[action.toStdString()] = names;
	RefreshHotkeys();
}

QString KbmSettingsDialog::HotkeyOn(const QString &input) const
{
	const std::string name = kbm::NormaliseInputName(input.toStdString());
	for(const auto &hotkey : sets[0].settings.hotkeys)
	{
		if(std::find(hotkey.second.begin(), hotkey.second.end(), name) != hotkey.second.end())
			return QString::fromStdString(hotkey.first);
	}
	return QString();
}

QStringList KbmSettingsDialog::SetsBinding(const QString &input) const
{
	const std::string name = kbm::NormaliseInputName(input.toStdString());
	QStringList found;
	for(size_t i = 0; i < sets.size(); i++)
	{
		if(sets[i].settings.bindings.count(name))
			found.append(i == 0 ? QStringLiteral("default") : QString::fromStdString(sets[i].name));
	}
	return found;
}

void KbmSettingsDialog::MoveHotkey(const QString &action, const QString &key)
{
	// a key has one job among the hotkeys: it leaves the action it had
	const std::string name = kbm::NormaliseInputName(key.toStdString());
	for(auto &hotkey : sets[0].settings.hotkeys)
		hotkey.second.erase(std::remove(hotkey.second.begin(), hotkey.second.end(), name), hotkey.second.end());
	SetHotkey(action, { key });
}

// True when the key may be given a button. A key that is a hotkey never reaches the buttons.
bool KbmSettingsDialog::FreeForBinding(const QString &input)
{
	const QString action = HotkeyOn(input);
	if(action.isEmpty())
		return true;
	QMessageBox::information(this, windowTitle(), tr("\"%1\" is the key for \"%2\" (General page), so it cannot press a button as well. Give that action another key first.")
		.arg(input, KbmHotkeyLabel(action)));
	return false;
}

void KbmSettingsDialog::AddKey()
{
	KbmKeyCaptureDialog capture(tr("Which key or button should do something new?"), this);
	if(capture.exec() != QDialog::Accepted || !FreeForBinding(capture.Name()))
		return;
	std::vector<kbm::Target> targets = Binding(capture.Name());
	if(ChooseTargets(this, capture.Name(), &targets))
		SetBinding(capture.Name(), targets);
}

void KbmSettingsDialog::ChangeKey()
{
	const QString old = SelectedInput();
	if(old.isEmpty())
		return;
	KbmKeyCaptureDialog capture(tr("Which key or button should do what \"%1\" does now?").arg(old), this);
	if(capture.exec() != QDialog::Accepted || capture.Name() == old || !FreeForBinding(capture.Name()))
		return;
	const std::vector<kbm::Target> taken = Binding(capture.Name());
	if(!taken.empty() && QMessageBox::question(this, windowTitle(),
		tr("\"%1\" already does: %2.\nGive it the new job instead?").arg(capture.Name(), DescribeTargets(taken))) != QMessageBox::Yes)
		return;
	const std::vector<kbm::Target> targets = Binding(old);
	SetBinding(old, {});
	SetBinding(capture.Name(), targets);
}

void KbmSettingsDialog::ChangeTargets()
{
	const QString input = SelectedInput();
	if(input.isEmpty())
		return;
	std::vector<kbm::Target> targets = Binding(input);
	if(ChooseTargets(this, input, &targets))
		SetBinding(input, targets);
}

void KbmSettingsDialog::RemoveKey()
{
	const QString input = SelectedInput();
	if(!input.isEmpty())
		SetBinding(input, {});
}

void KbmSettingsDialog::ChangeHotkey()
{
	const int row = hotkeys_table->currentRow();
	if(row < 0)
		return;
	const QString action = hotkeys_table->item(row, 0)->data(Qt::UserRole).toString();
	KbmKeyCaptureDialog capture(tr("Which key should be: %1?").arg(KbmHotkeyLabel(action)), this);
	if(capture.exec() != QDialog::Accepted)
		return;
	const QString key = capture.Name();
	const QString other = HotkeyOn(key);
	if(!other.isEmpty() && other != action && QMessageBox::question(this, windowTitle(),
		tr("\"%1\" is the key for \"%2\" now. Use it for \"%3\" instead?").arg(key, KbmHotkeyLabel(other), KbmHotkeyLabel(action))) != QMessageBox::Yes)
		return;
	const QStringList bound = SetsBinding(key);
	if(!bound.isEmpty() && QMessageBox::question(this, windowTitle(),
		tr("\"%1\" presses a button in the key set %2. As the key for \"%3\" it will no longer do that. Use it anyway?")
			.arg(key, bound.join(QStringLiteral(", ")), KbmHotkeyLabel(action))) != QMessageBox::Yes)
		return;
	MoveHotkey(action, key);
}

void KbmSettingsDialog::ClearHotkey()
{
	const int row = hotkeys_table->currentRow();
	if(row >= 0)
		SetHotkey(hotkeys_table->item(row, 0)->data(Qt::UserRole).toString(), {});
}

QString KbmSettingsDialog::Text()
{
	StoreSet();
	return QString::fromStdString(kbm::WriteSettingsText(sets, current == 0 ? std::string() : sets[static_cast<size_t>(current)].name));
}

bool KbmSettingsDialog::Save(QString *error)
{
	const QByteArray text = Text().toUtf8();
	// This screen writes the file fresh, so the comments of a hand-written file do not
	// survive. A file this screen did not write is therefore kept next to the new one as
	// .bak, and stays there through later saves. A file with a mistake in it, which this
	// screen could not show, is kept as .mistake.bak.
	QFile old(file_path);
	if(old.open(QIODevice::ReadOnly))
	{
		const QByteArray before = old.readAll();
		old.close();
		const bool written_here = before.contains(kbm::SETTINGS_SCREEN_MARK);
		QString keep_as;
		if(file_had_mistake)
			keep_as = QStringLiteral(".mistake.bak");
		else if(!written_here)
			keep_as = QStringLiteral(".bak");
		if(!keep_as.isEmpty() && before != text)
		{
			QSaveFile backup(file_path + keep_as);
			if(backup.open(QIODevice::WriteOnly) && backup.write(before) == before.size())
				backup.commit();
		}
	}
	QSaveFile out(file_path);
	if(!out.open(QIODevice::WriteOnly) || out.write(text) != text.size() || !out.commit())
	{
		if(error)
			*error = out.errorString();
		return false;
	}
	return true;
}

void KbmSettingsDialog::accept()
{
	QString error;
	if(!Save(&error))
	{
		QMessageBox::warning(this, windowTitle(), tr("Could not write %1: %2").arg(file_path, error));
		return;
	}
	QDialog::accept();
}

// --------------------------------------------------------------------------
void KbmOpenSettings(KbmInput *kbm, QWidget *parent)
{
	static QPointer<KbmSettingsDialog> open_dialog;
	if(open_dialog)
	{
		open_dialog->raise();
		open_dialog->activateWindow();
		return;
	}
	if(!kbm)
		return;
	auto *dialog = new KbmSettingsDialog(kbm->SettingsFile().isEmpty() ? KbmInput::SettingsPath() : kbm->SettingsFile(), parent);
	dialog->setAttribute(Qt::WA_DeleteOnClose);
	open_dialog = dialog;
	QPointer<KbmInput> input(kbm);
	QObject::connect(dialog, &QDialog::accepted, dialog, [input]() {
		// the new keys and values take effect at once
		if(input)
			input->LoadSettings(input->SettingsFile());
	});
	// Over the game picture, also when that is full screen: the dialog belongs to its window.
	dialog->winId();
	if(dialog->windowHandle() && kbm->Window())
		dialog->windowHandle()->setTransientParent(kbm->Window());
	dialog->show();
	dialog->raise();
	dialog->activateWindow();
}

int KbmRunSettings()
{
	QString path;
	{
		KbmInput kbm;
		kbm.LoadSettings(); // makes the file on first use
		path = kbm.SettingsFile();
	}
	KbmSettingsDialog dialog(path);
	dialog.exec();
	return 0;
}
