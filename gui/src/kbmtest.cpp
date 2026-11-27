// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// Keyboard and mouse test that needs no console:
//
//     chiaki --kbm-test     a window with a mock console and a small practice range
//     chiaki --kbm-check    the automatic checks only, as text, for scripts
//
// The window uses the same KbmInput object as a real stream: the same key names, the same
// mouse capture and the same conversion to the controller state chiaki-ng sends. That state
// is then turned into packets with the library functions the real sender uses, and a mock
// console decodes the packet bytes (see kbmmockconsole.h). The picture of the controller and
// the practice range are drawn only from what the mock console decoded.

#include "kbminput.h"
#include "kbmmockconsole.h"
#include "kbmmockgame.h"
#include "kbmsettingsdialog.h"

#include <QApplication>
#include <QCloseEvent>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLoggingCategory>
#include <QPalette>
#include <QSet>
#include <QSysInfo>
#include <QTextStream>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

#include <cmath>
#include <deque>
#include <memory>
#include <random>

namespace
{

// What the mock console should end up with for a state chiaki-ng wanted to send. This is
// the tester's own answer sheet: it is written here by button name, and shares nothing with
// the packet code in the library or with the mock console's decoder.
kbm::ConsoleState ConsoleStateFor(const ChiakiControllerState &state)
{
	static const struct { uint32_t chiaki; uint32_t console; } buttons[] = {
		{ CHIAKI_CONTROLLER_BUTTON_CROSS, kbm::CONSOLE_CROSS },
		{ CHIAKI_CONTROLLER_BUTTON_MOON, kbm::CONSOLE_CIRCLE },
		{ CHIAKI_CONTROLLER_BUTTON_BOX, kbm::CONSOLE_SQUARE },
		{ CHIAKI_CONTROLLER_BUTTON_PYRAMID, kbm::CONSOLE_TRIANGLE },
		{ CHIAKI_CONTROLLER_BUTTON_DPAD_LEFT, kbm::CONSOLE_DPAD_LEFT },
		{ CHIAKI_CONTROLLER_BUTTON_DPAD_RIGHT, kbm::CONSOLE_DPAD_RIGHT },
		{ CHIAKI_CONTROLLER_BUTTON_DPAD_UP, kbm::CONSOLE_DPAD_UP },
		{ CHIAKI_CONTROLLER_BUTTON_DPAD_DOWN, kbm::CONSOLE_DPAD_DOWN },
		{ CHIAKI_CONTROLLER_BUTTON_L1, kbm::CONSOLE_L1 },
		{ CHIAKI_CONTROLLER_BUTTON_R1, kbm::CONSOLE_R1 },
		{ CHIAKI_CONTROLLER_BUTTON_L3, kbm::CONSOLE_L3 },
		{ CHIAKI_CONTROLLER_BUTTON_R3, kbm::CONSOLE_R3 },
		{ CHIAKI_CONTROLLER_BUTTON_OPTIONS, kbm::CONSOLE_OPTIONS },
		{ CHIAKI_CONTROLLER_BUTTON_SHARE, kbm::CONSOLE_CREATE },
		{ CHIAKI_CONTROLLER_BUTTON_TOUCHPAD, kbm::CONSOLE_TOUCHPAD },
		{ CHIAKI_CONTROLLER_BUTTON_PS, kbm::CONSOLE_PS },
	};
	kbm::ConsoleState want;
	for(const auto &b : buttons)
	{
		if(state.buttons & b.chiaki)
			want.buttons |= b.console;
	}
	want.l2 = state.l2_state;
	want.r2 = state.r2_state;
	want.left_x = state.left_x;
	want.left_y = state.left_y;
	want.right_x = state.right_x;
	want.right_y = state.right_y;
	// fingers on the touchpad: the console gives each its first free place
	int place = 0;
	for(const ChiakiControllerTouch &touch : state.touches)
	{
		if(touch.id < 0 || place >= 2)
			continue;
		want.touches[place].down = true;
		want.touches[place].id = static_cast<uint8_t>(touch.id);
		want.touches[place].x = touch.x;
		want.touches[place].y = touch.y;
		place++;
	}
	return want;
}

// The same answer sheet, but worked out from what the settings file says a key presses.
kbm::ConsoleState ConsoleStateFor(const std::vector<kbm::Target> &targets, const kbm::Settings &settings)
{
	static const struct { kbm::Target target; uint32_t console; } buttons[] = {
		{ kbm::Target::Cross, kbm::CONSOLE_CROSS }, { kbm::Target::Circle, kbm::CONSOLE_CIRCLE },
		{ kbm::Target::Square, kbm::CONSOLE_SQUARE }, { kbm::Target::Triangle, kbm::CONSOLE_TRIANGLE },
		{ kbm::Target::L1, kbm::CONSOLE_L1 }, { kbm::Target::R1, kbm::CONSOLE_R1 },
		{ kbm::Target::L3, kbm::CONSOLE_L3 }, { kbm::Target::R3, kbm::CONSOLE_R3 },
		{ kbm::Target::Share, kbm::CONSOLE_CREATE }, { kbm::Target::Options, kbm::CONSOLE_OPTIONS },
		{ kbm::Target::PS, kbm::CONSOLE_PS }, { kbm::Target::Touchpad, kbm::CONSOLE_TOUCHPAD },
		{ kbm::Target::DpadUp, kbm::CONSOLE_DPAD_UP }, { kbm::Target::DpadDown, kbm::CONSOLE_DPAD_DOWN },
		{ kbm::Target::DpadLeft, kbm::CONSOLE_DPAD_LEFT }, { kbm::Target::DpadRight, kbm::CONSOLE_DPAD_RIGHT },
	};
	kbm::ConsoleState want;
	for(kbm::Target target : targets)
	{
		for(const auto &b : buttons)
		{
			if(b.target == target)
				want.buttons |= b.console;
		}
	}
	// triggers, sticks and the first point of a swipe are plain numbers; kbmcore works them
	// out from the settings alone
	const kbm::PadState numbers = kbm::ExpectedStateFor(targets, settings);
	if(numbers.touch)
	{
		want.touches[0].down = true;
		want.touches[0].id = numbers.touch_id;
		want.touches[0].x = numbers.touch_x;
		want.touches[0].y = numbers.touch_y;
	}
	want.l2 = numbers.l2;
	want.r2 = numbers.r2;
	want.left_x = numbers.left_x;
	want.left_y = numbers.left_y;
	want.right_x = numbers.right_x;
	want.right_y = numbers.right_y;
	return want;
}

QString DescribeConsoleState(const kbm::ConsoleState &state)
{
	QStringList parts;
	for(uint32_t bit = 1; bit <= kbm::CONSOLE_TOUCHPAD; bit <<= 1)
	{
		if(state.buttons & bit)
			parts.append(QString::fromLatin1(kbm::ConsoleButtonName(bit)));
	}
	if(state.l2)
		parts.append(QStringLiteral("L2 %1").arg(state.l2));
	if(state.r2)
		parts.append(QStringLiteral("R2 %1").arg(state.r2));
	if(state.left_x || state.left_y)
		parts.append(QStringLiteral("left stick (%1, %2)").arg(state.left_x).arg(state.left_y));
	if(state.right_x || state.right_y)
		parts.append(QStringLiteral("right stick (%1, %2)").arg(state.right_x).arg(state.right_y));
	for(const kbm::ConsoleTouch &touch : state.touches)
	{
		if(touch.down)
			parts.append(QStringLiteral("touchpad finger at (%1, %2)").arg(touch.x).arg(touch.y));
	}
	return parts.isEmpty() ? QStringLiteral("nothing pressed") : parts.join(QStringLiteral(", "));
}

QString Hex(const std::vector<uint8_t> &bytes, int per_line, const QString &indent)
{
	if(bytes.empty())
		return indent + QStringLiteral("-");
	QString text;
	for(size_t i = 0; i < bytes.size(); i++)
	{
		if(i % per_line == 0)
			text += (i ? QStringLiteral("\n") : QString()) + indent;
		else
			text += QLatin1Char(' ');
		text += QStringLiteral("%1").arg(bytes[i], 2, 16, QLatin1Char('0'));
	}
	return text;
}

struct WireCheckResult
{
	int tested = 0;
	int failed = 0;
	QStringList lines;
};

// Every key and button from the settings on its own, through the packets and the mock
// console: does the console end up with what the settings say, and does it let go again?
WireCheckResult RunWireCheck(const KbmCheckResult &check, const kbm::Settings &settings)
{
	WireCheckResult result;
	for(const KbmBindingProbe &probe : check.probes)
	{
		kbm::MockConsole console;
		QString problem;
		kbm::WireSender wire([&console, &problem](const kbm::WirePacket &packet) {
			std::string error;
			if(!console.Receive(packet, &error))
				problem = QString::fromStdString(error);
		});
		wire.Send(probe.held);
		const kbm::ConsoleState held = console.State();
		bool ok = held == ConsoleStateFor(probe.targets, settings);
		QString note;
		if(!ok)
			note = QStringLiteral("  (the settings say: %1)").arg(DescribeConsoleState(ConsoleStateFor(probe.targets, settings)));
		wire.Send(probe.released);
		if(console.State() != kbm::ConsoleState())
		{
			ok = false;
			note += QStringLiteral("  (stays pressed after release)");
		}
		if(!problem.isEmpty())
		{
			ok = false;
			note += QStringLiteral("  (packet refused: %1)").arg(problem);
		}
		result.tested++;
		if(!ok)
			result.failed++;
		result.lines.append(QStringLiteral("%1  %2 -> mock console: %3%4")
			.arg(ok ? QStringLiteral("ok  ") : QStringLiteral("FAIL"))
			.arg(QStringLiteral("\"%1\"").arg(probe.name), -16)
			.arg(DescribeConsoleState(held), note));
	}
	return result;
}

// A stand-in for the network between chiaki-ng and the console. A real network loses some
// packets and delivers the rest a little late and not always in order; this does the same on
// request, so that the repeats the sender makes for exactly that case can be watched working.
class TestLine
{
	public:
		int loss_percent = 0;
		int delay_ms = 0;
		quint64 dropped = 0;

		bool Perfect() const { return loss_percent == 0 && delay_ms == 0; }

		void Send(const kbm::WirePacket &packet, qint64 now_ms)
		{
			if(loss_percent > 0 && static_cast<int>(random() % 100) < loss_percent)
			{
				dropped++;
				return;
			}
			qint64 due = now_ms;
			if(delay_ms > 0)
				due += delay_ms * (80 + static_cast<int>(random() % 41)) / 100; // 80 % to 120 % of the delay
			waiting.push_back({ due, packet });
		}

		/// Hands over every packet whose time has come.
		template<typename Receive> void Deliver(qint64 now_ms, Receive receive)
		{
			for(auto it = waiting.begin(); it != waiting.end();)
			{
				if(it->due_ms <= now_ms)
				{
					receive(it->packet);
					it = waiting.erase(it);
				}
				else
					++it;
			}
		}

	private:
		struct Waiting { qint64 due_ms; kbm::WirePacket packet; };
		std::deque<Waiting> waiting;
		std::mt19937 random { 20261127u };
};

// The test log: every key and click as the system reported it, every note, and every change
// the mock console saw. It is written next to the settings file, new on every start.
class TestLog
{
	public:
		void Open(const QString &path)
		{
			file.setFileName(path);
			if(!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
				return;
			clock.start();
			instance = this;
			previous = qInstallMessageHandler(&TestLog::Handler);
		}

		~TestLog()
		{
			if(instance == this)
			{
				qInstallMessageHandler(previous);
				instance = nullptr;
			}
		}

		bool IsOpen() const { return file.isOpen(); }
		QString Path() const { return file.fileName(); }

		void Line(const QString &text)
		{
			if(!file.isOpen() || lines > MAX_LINES)
				return;
			const QString line = lines == MAX_LINES
				? QStringLiteral("(the log is full: nothing more is written)\n")
				: QStringLiteral("%1  %2\n").arg(clock.elapsed() / 1000.0, 9, 'f', 3).arg(text);
			lines++;
			file.write(line.toUtf8());
			file.flush();
		}

	private:
		static void Handler(QtMsgType type, const QMessageLogContext &context, const QString &message)
		{
			// a held key reports itself about thirty times a second: one line per real press is enough
			if(instance && context.category && qstrcmp(context.category, "chiaki.kbm") == 0
				&& !message.contains(QLatin1String(" repeat=true")))
				instance->Line(message);
			if(previous)
				previous(type, context, message);
		}

		static const int MAX_LINES = 50000;
		static TestLog *instance;
		static QtMessageHandler previous;
		QFile file;
		QElapsedTimer clock;
		int lines = 0;
};

TestLog *TestLog::instance = nullptr;
QtMessageHandler TestLog::previous = nullptr;

class KbmTestWindow : public QWidget
{
	public:
		KbmTestWindow()
		{
			setWindowTitle(QStringLiteral("chiaki-ng keyboard and mouse test: mock console and practice range (no PS5 needed)"));
			resize(1200, 740);
			setMinimumSize(900, 600);
			setFocusPolicy(Qt::StrongFocus);
			setMouseTracking(true);
			setObjectName(QStringLiteral("kbmTestWindow"));
			QPalette colours = palette();
			colours.setColor(QPalette::Window, QColor(0x14, 0x17, 0x1c));
			colours.setColor(QPalette::WindowText, QColor(0xe8, 0xee, 0xf7));
			setPalette(colours);
			setAutoFillBackground(true);

			kbm = new KbmInput(this);
			kbm->LoadSettings();
			RunChecks();

			clock.start();
			// chiaki-ng's packets go onto the test line; the mock console gets what comes out of it
			wire.reset(new kbm::WireSender([this](const kbm::WirePacket &packet) {
				line.Send(packet, clock.elapsed());
			}));
			StartLog();

			auto *rows = new QVBoxLayout(this);
			rows->setContentsMargins(12, 12, 12, 10);
			rows->setSpacing(10);
			auto *columns = new QHBoxLayout();
			columns->setSpacing(12);
			rows->addLayout(columns, 1);

			game = new KbmMockGame(this);
			game->setObjectName(QStringLiteral("kbmMockGame"));
			game->SetConsole(&console);
			game->SetCameraView(true); // the view for judging aim; C switches to the map
			Passive(game);
			columns->addWidget(game, 1);

			auto *side = new QWidget(this);
			side->setFixedWidth(400);
			Passive(side);
			auto *side_layout = new QVBoxLayout(side);
			side_layout->setContentsMargins(0, 0, 0, 0);
			side_layout->setSpacing(8);
			status = MakeLabel(side, false, 15);
			status->setObjectName(QStringLiteral("kbmStatus"));
			status->setMinimumHeight(44);
			pad = new KbmPadView(side);
			pad->setObjectName(QStringLiteral("kbmPadView"));
			pad->SetConsole(&console);
			pad->setFixedHeight(214);
			Passive(pad);
			live = MakeLabel(side, true, 12);
			live->setObjectName(QStringLiteral("kbmLive"));
			side_layout->addWidget(status);
			side_layout->addWidget(pad);
			side_layout->addWidget(live);
			side_layout->addStretch(1);
			columns->addWidget(side);

			report = MakeLabel(this, true, 12);
			report->setObjectName(QStringLiteral("kbmReport"));
			rows->addWidget(report);

			connect(kbm, &KbmInput::StateChanged, this, [this]() { SendState(); });
			connect(kbm, &KbmInput::CaptureChanged, this, [this](bool captured) {
				text_stale = true;
				log.Line(captured
					? QStringLiteral("captured. Mouse movement: %1").arg(kbm->HasNativeMouse()
						? QStringLiteral("read from the operating system") : QStringLiteral("pointer re-centred (basic mode)"))
					: QStringLiteral("released. Packets so far: stick %1, button %2, refused %3, lost on the test line %4")
						.arg(console.state_packets).arg(console.history_packets).arg(console.bad_packets).arg(line.dropped));
			});
			connect(kbm, &KbmInput::InputSeen, this, [this](const QString &name, const QString &does) {
				last_input = QStringLiteral("\"%1\" -> %2").arg(name, does);
				text_stale = true;
			});
			connect(kbm, &KbmInput::Message, this, [this](const QString &text) {
				last_message = text;
				text_stale = true;
			});
			// the settings screen (F2 while playing, S while the mouse is free), and what follows from it
			connect(kbm, &KbmInput::SettingsRequested, this, [this]() { KbmOpenSettings(kbm, this); });
			connect(kbm, &KbmInput::SettingsChanged, this, [this]() {
				RunChecks();
				log.Line(QStringLiteral("settings in use: key set \"%1\", %2 keys").arg(kbm->Profile().isEmpty() ? QStringLiteral("default") : kbm->Profile()).arg(kbm->GetSettings().bindings.size()));
				text_stale = true;
			});
			// the mock console's on-screen keyboard: what the keys type arrives here
			connect(kbm, &KbmInput::ConsoleTextChanged, this, [this](const QString &text) {
				game->SetConsoleKeyboard(true, text);
				log.Line(QStringLiteral("console text: \"%1\"").arg(text));
			});
			connect(kbm, &KbmInput::ConsoleTextAccepted, this, [this]() {
				log.Line(QStringLiteral("console text accepted: \"%1\"").arg(kbm->TypedText()));
				game->ConsoleTextDone(kbm->TypedText(), true);
				kbm->ConsoleKeyboardClosed();
				text_stale = true;
			});
			connect(kbm, &KbmInput::ConsoleTextRejected, this, [this]() {
				log.Line(QStringLiteral("console text cancelled"));
				game->ConsoleTextDone(QString(), false);
				kbm->ConsoleKeyboardClosed();
				text_stale = true;
			});

			SendState();
			RefreshText();
			auto *timer = new QTimer(this);
			timer->setTimerType(Qt::PreciseTimer);
			connect(timer, &QTimer::timeout, this, [this]() { Frame(); });
			timer->start(5);
		}

		const KbmCheckResult &Check() const { return check; }
		const WireCheckResult &WireCheck() const { return wire_check; }

	protected:
		bool event(QEvent *e) override
		{
			if(QWindow *handle = windowHandle())
			{
				if(kbm->HandleWindowEvent(handle, e, false))
					return true;
			}
			return QWidget::event(e);
		}

		void closeEvent(QCloseEvent *e) override
		{
			QWidget::closeEvent(e);
			qApp->quit(); // this window is the whole program in test mode
		}

		// Keys arrive here only while the mouse is free (while captured they are controller
		// buttons): L and K set how bad the test line is.
		void keyPressEvent(QKeyEvent *e) override
		{
			static const int losses[] = { 0, 5, 20, 50 };
			static const int delays[] = { 0, 30, 80, 150 };
			if(!kbm->IsCaptured() && !e->isAutoRepeat() && (e->key() == Qt::Key_L || e->key() == Qt::Key_K))
			{
				const bool loss = e->key() == Qt::Key_L;
				int &value = loss ? line.loss_percent : line.delay_ms;
				const int *steps = loss ? losses : delays;
				int next = 0;
				for(int i = 0; i < 4; i++)
				{
					if(steps[i] == value)
						next = steps[(i + 1) % 4];
				}
				value = next;
				longest_late_ms = latest_late_ms = 0;
				log.Line(QStringLiteral("test line: %1 % of packets lost, %2 ms delay").arg(line.loss_percent).arg(line.delay_ms));
				text_stale = true;
				e->accept();
				return;
			}
			if(!kbm->IsCaptured() && !e->isAutoRepeat())
			{
				if(e->key() == Qt::Key_S)
				{
					KbmOpenSettings(kbm, this);
					e->accept();
					return;
				}
				if(e->key() == Qt::Key_C)
				{
					game->SetCameraView(!game->CameraView());
					log.Line(game->CameraView() ? QStringLiteral("camera view") : QStringLiteral("map view"));
					text_stale = true;
					e->accept();
					return;
				}
				if(e->key() == Qt::Key_T)
				{
					// as if a game on the console had opened its on-screen keyboard
					kbm->ConsoleKeyboardOpened(QString());
					game->SetConsoleKeyboard(true, QString());
					log.Line(QStringLiteral("the mock console opened its on-screen keyboard"));
					text_stale = true;
					e->accept();
					return;
				}
			}
			QWidget::keyPressEvent(e);
		}

	private:
		// clicks, mouse movement and keys must reach the window itself, not its parts
		static void Passive(QWidget *widget)
		{
			widget->setAttribute(Qt::WA_TransparentForMouseEvents);
			widget->setFocusPolicy(Qt::NoFocus);
		}

		QLabel *MakeLabel(QWidget *parent, bool monospace, int pixel_size)
		{
			auto *label = new QLabel(parent);
			label->setTextFormat(Qt::PlainText);
			label->setWordWrap(true); // long notes must not widen the window
			label->setAlignment(Qt::AlignLeft | Qt::AlignTop);
			Passive(label);
			QFont font = monospace ? QFontDatabase::systemFont(QFontDatabase::FixedFont) : label->font();
			font.setPixelSize(pixel_size);
			label->setFont(font);
			return label;
		}

		// Both automatic checks and the key list, from the settings in use. Run again
		// whenever the settings change.
		void RunChecks()
		{
			check = kbm->RunBindingCheck();
			wire_check = RunWireCheck(check, kbm->GetSettings());
			QStringList keys;
			for(const auto &binding : kbm->GetSettings().bindings)
			{
				QStringList does;
				for(kbm::Target target : binding.second)
					does.append(QString::fromLatin1(kbm::TargetName(target)));
				keys.append(QStringLiteral("%1=%2").arg(QString::fromStdString(binding.first).replace(QLatin1Char(' '), QLatin1Char('_')), does.join(QLatin1Char('+'))));
			}
			key_list = keys.join(QStringLiteral("  "));
		}

		void StartLog()
		{
			const QString path = QFileInfo(kbm->SettingsFile()).absoluteDir().filePath(QStringLiteral("ps5_kbm_test_log.txt"));
			log.Open(path);
			if(!log.IsOpen())
				return;
			QLoggingCategory::setFilterRules(QStringLiteral("chiaki.kbm.debug=true")); // every key and click
			log.Line(QStringLiteral("chiaki-ng keyboard and mouse test, %1").arg(QDateTime::currentDateTime().toString(Qt::ISODate)));
			log.Line(QStringLiteral("system: %1 (%2), Qt %3").arg(QSysInfo::prettyProductName(), QSysInfo::currentCpuArchitecture(), QString::fromLatin1(qVersion())));
			log.Line(QStringLiteral("settings file: %1").arg(kbm->SettingsFile()));
			if(!kbm->SettingsProblem().isEmpty())
				log.Line(QStringLiteral("settings problem: %1").arg(kbm->SettingsProblem()));
			log.Line(QStringLiteral("automatic checks: %1 of %2 keys and buttons do what the settings say, %3 of %4 arrive correctly at the mock console")
				.arg(check.tested - check.failed).arg(check.tested).arg(wire_check.tested - wire_check.failed).arg(wire_check.tested));
			for(const QStringList *lines : { &check.lines, &wire_check.lines })
			{
				for(const QString &text : *lines)
				{
					if(text.startsWith(QStringLiteral("FAIL")))
						log.Line(text);
				}
			}
			log.Line(QStringLiteral("times are seconds since the start. \"key\" and \"mouse\" lines are what the system reported (key repeats left out); \"console\" lines are what the mock console decoded."));
		}

		// what StreamSession does with a new state: hand it to the feedback sender
		void SendState()
		{
			const ChiakiControllerState state = kbm->GetState();
			wanted = ConsoleStateFor(state);
			in_flight.push_back({ clock.elapsed(), wanted });
			if(in_flight.size() > 4000)
				in_flight.pop_front();
			wire->Send(state);
			Pump();
			states_sent++;
			// on a perfect line the console must have it at once; on a bad line it may take a moment
			if(line.Perfect() && console.State() != wanted)
				states_different++;
			text_stale = true;
		}

		// packets that have crossed the test line reach the mock console
		void Pump()
		{
			line.Deliver(clock.elapsed(), [this](const kbm::WirePacket &packet) {
				const quint64 changes_before = console.events_applied;
				std::string error;
				if(!console.Receive(packet, &error))
				{
					last_refusal = QString::fromStdString(error);
					log.Line(QStringLiteral("console refused a packet: %1").arg(last_refusal));
				}
				const std::deque<std::string> &recent = console.RecentEvents();
				const size_t fresh = static_cast<size_t>(qMin<quint64>(console.events_applied - changes_before, recent.size()));
				for(size_t i = recent.size() - fresh; i < recent.size(); i++)
				{
					// a finger that travels gets a line where it goes down and one where it
					// lifts, not one for every point in between
					const QString event = QString::fromStdString(recent[i]);
					const QStringList words = event.split(QLatin1Char(' '));
					if(words.size() > 2 && words.at(0) == QLatin1String("touch"))
					{
						const int finger = words.at(1).toInt();
						if(words.at(2) == QLatin1String("down"))
						{
							if(fingers_logged.contains(finger))
								continue;
							fingers_logged.insert(finger);
						}
						else
							fingers_logged.remove(finger);
					}
					// a trigger that travels (ramp_ms) gets a line at each end and every fifth
					// of the way, not one for every step
					if(words.size() == 2 && (words.at(0) == QLatin1String("L2") || words.at(0) == QLatin1String("R2")))
					{
						int &logged = words.at(0) == QLatin1String("L2") ? l2_logged : r2_logged;
						const int level = words.at(1).toInt();
						if(level != 0 && level != 255 && qAbs(level - logged) < 51)
							continue;
						logged = level;
					}
					log.Line(QStringLiteral("console: %1").arg(event));
				}
			});

			// How late did it arrive? Find the newest state chiaki-ng sent that the console now
			// has; the time since that state was sent is how long it took to get there.
			const qint64 now_ms = clock.elapsed();
			for(size_t i = in_flight.size(); i-- > 0;)
			{
				if(in_flight[i].state == console.State())
				{
					if(i > 0 || !in_flight[i].arrived)
						latest_late_ms = now_ms - in_flight[i].sent_ms;
					longest_late_ms = qMax(longest_late_ms, latest_late_ms);
					in_flight[i].arrived = true;
					in_flight.erase(in_flight.begin(), in_flight.begin() + static_cast<std::ptrdiff_t>(i));
					break;
				}
			}
		}

		void Frame()
		{
			const qint64 now_ms = clock.elapsed();
			wire->Tick(static_cast<uint64_t>(now_ms)); // the sender's repeats
			Pump();

			if(now_ms - last_frame_ms < 15)
				return;
			game->Advance((now_ms - last_frame_ms) / 1000.0);
			last_frame_ms = now_ms;
			game->update();
			pad->update();

			// the sticks, a few times a second while they move
			const kbm::ConsoleState &got = console.State();
			if((got.left_x != logged.left_x || got.left_y != logged.left_y || got.right_x != logged.right_x || got.right_y != logged.right_y)
				&& now_ms - last_stick_log_ms >= 250)
			{
				last_stick_log_ms = now_ms;
				logged = got;
				log.Line(QStringLiteral("console: left stick (%1, %2), right stick (%3, %4)")
					.arg(got.left_x).arg(got.left_y).arg(got.right_x).arg(got.right_y));
			}

			if(text_stale || now_ms - last_text_ms >= 250)
			{
				if(now_ms - last_text_ms >= 60)
					RefreshText();
			}
		}

		void RefreshText()
		{
			text_stale = false;
			last_text_ms = clock.elapsed();
			const kbm::Settings &s = kbm->GetSettings();
			if(!kbm->IsEnabled())
				status->setText(QStringLiteral("Keyboard and mouse play is switched off (enabled = false in the settings file)."));
			else if(kbm->IsCaptured() && kbm->IsTyping())
				status->setText(QStringLiteral("TYPING for the console. Enter sends, Esc cancels."));
			else if(kbm->IsCaptured())
				status->setText(QStringLiteral("CAPTURED. Press keys and move the mouse. %1")
					.arg(s.hotkeys.count("toggle_capture") && !s.hotkeys.at("toggle_capture").empty()
						? QStringLiteral("%1 gives the mouse back.").arg(QString::fromStdString(s.hotkeys.at("toggle_capture").front()).toUpper())
						: QString()));
			else
				status->setText(QStringLiteral("Click in this window to capture the mouse and keyboard."));

			// everything in this column comes from the mock console: what it decoded from the packet bytes
			const kbm::ConsoleState &got = console.State();
			QString text;
			QTextStream out(&text);
			out << "RECEIVED BY THE MOCK CONSOLE\n";
			out << "  " << DescribeConsoleState(got) << "\n";
			out << QStringLiteral("  left stick   x %1   y %2\n").arg(int(got.left_x), 6).arg(int(got.left_y), 6);
			out << QStringLiteral("  right stick  x %1   y %2\n").arg(int(got.right_x), 6).arg(int(got.right_y), 6);
			out << QStringLiteral("  L2 %1   R2 %2   (0 to 255)\n").arg(int(got.l2), 3).arg(int(got.r2), 3);
			out << "\nPACKETS\n";
			out << "  stick packets " << console.state_packets << "   button packets " << console.history_packets << "\n";
			out << "  changes " << console.events_applied << "   repeats " << console.repeats_ignored
				<< "   refused " << console.bad_packets << "   lost " << console.events_lost << "\n";
			out << "  last stick packet:\n" << Hex(console.LastStatePayload(), 14, QStringLiteral("    ")) << "\n";
			out << "  last button packet:\n" << Hex(console.LastHistoryPayload(), 14, QStringLiteral("    ")) << "\n";
			out << "\nSAME AS WHAT CHIAKI-NG SENT\n";
			if(states_different)
				out << "  " << QStringLiteral("NO: %1 of %2 states arrived different").arg(states_different).arg(states_sent) << "\n";
			else if(line.Perfect())
				out << "  " << QStringLiteral("yes, all %1 states so far").arg(states_sent) << "\n";
			else if(console.State() != wanted)
				out << "  " << QStringLiteral("catching up (arrived up to %1 ms late)").arg(longest_late_ms) << "\n";
			else
				out << "  " << QStringLiteral("yes, caught up (arrived up to %1 ms late)").arg(longest_late_ms) << "\n";
			if(!last_refusal.isEmpty())
				out << "  refused: " << last_refusal << "\n";
			out << QStringLiteral("  test line: %1 % lost, %2 ms delay, dropped %3\n").arg(line.loss_percent).arg(line.delay_ms).arg(line.dropped);
			// newest first, so that the latest one shows however little room the window leaves
			out << "\nLAST CHANGES AT THE CONSOLE (newest first)\n";
			const std::deque<std::string> &recent = console.RecentEvents();
			const size_t first = recent.size() > 4 ? recent.size() - 4 : 0;
			if(recent.empty())
				out << "  -\n";
			for(size_t i = recent.size(); i-- > first;)
				out << "  " << QString::fromStdString(recent[i]) << "\n";
			live->setText(text);

			// the strip along the bottom: what the keyboard and mouse side is doing, and the checks
			QString rep;
			QTextStream r(&rep);
			r << "Last key or button: " << (last_input.isEmpty() ? QStringLiteral("-") : last_input);
			r << "     Mouse movement: " << (kbm->IsCaptured()
				? (!kbm->HasNativeMouse() ? QStringLiteral("pointer re-centred (basic mode)")
					: kbm->MouseIsRaw() ? QStringLiteral("from the mouse itself, no pointer acceleration")
					: QStringLiteral("from the system, with its pointer acceleration"))
				: QStringLiteral("-"));
			if(kbm->IsCaptured())
				r << "     System keys: " << (kbm->SystemKeysBlocked() ? "kept from the system" : "not blocked");
			r << "\n";
			if(!last_message.isEmpty())
				r << "Note: " << QString(last_message).replace(QLatin1Char('\n'), QLatin1Char(' ')) << "\n";
			r << "Automatic checks: " << (check.tested - check.failed) << " of " << check.tested << " keys and buttons do what the settings say, "
				<< (wire_check.tested - wire_check.failed) << " of " << wire_check.tested << " arrive correctly at the mock console\n";
			for(const QString &warning : check.warnings)
				r << "  note: " << warning << "\n";
			for(const QStringList *lines : { &check.lines, &wire_check.lines })
			{
				for(const QString &line : *lines)
				{
					if(line.startsWith(QStringLiteral("FAIL")))
						r << "  " << line << "\n";
				}
			}
			r << "Key set: " << (kbm->Profile().isEmpty() ? QStringLiteral("default") : kbm->Profile())
				<< "     While the mouse is free:  S settings   C camera or map view   T console keyboard   L, K a worse line\n";
			r << "Your keys: " << key_list << "\n";
			r << "Settings file: " << kbm->SettingsFile();
			if(log.IsOpen())
				r << "     Log: " << log.Path();
			report->setText(rep);
		}

		KbmInput *kbm = nullptr;
		KbmCheckResult check;
		WireCheckResult wire_check;
		kbm::MockConsole console;
		kbm::ConsoleState wanted; // what the console should have once the last state has arrived
		kbm::ConsoleState logged;
		TestLine line;
		TestLog log;
		std::unique_ptr<kbm::WireSender> wire;
		KbmMockGame *game = nullptr;
		KbmPadView *pad = nullptr;
		QLabel *status = nullptr;
		QLabel *live = nullptr;
		QLabel *report = nullptr;
		QElapsedTimer clock;
		qint64 last_frame_ms = 0;
		qint64 last_text_ms = 0;
		qint64 last_stick_log_ms = 0;
		struct InFlight { qint64 sent_ms; kbm::ConsoleState state; bool arrived = false; };
		std::deque<InFlight> in_flight; // states sent that the console has not been seen to reach yet
		qint64 latest_late_ms = 0;
		qint64 longest_late_ms = 0;
		bool text_stale = true;
		quint64 states_sent = 0;
		quint64 states_different = 0;
		QString last_input;
		QString last_message;
		QString last_refusal;
		QSet<int> fingers_logged; // touchpad fingers whose "down" line is in the log
		int l2_logged = 0, r2_logged = 0; // the trigger levels last written to the log
		QString key_list;
};

void PrintCheck(const KbmInput &kbm, const KbmCheckResult &check, const WireCheckResult &wire_check)
{
	QTextStream out(stdout);
	out << "Settings file: " << kbm.SettingsFile() << "\n";
	out << "Check 1: what chiaki-ng would send for each key and button\n";
	for(const QString &line : check.lines)
		out << "  " << line << "\n";
	out << "Check 2: what the mock console decodes from the packets\n";
	for(const QString &line : wire_check.lines)
		out << "  " << line << "\n";
	for(const QString &warning : check.warnings)
		out << "  note: " << warning << "\n";
	out << "Automatic check: " << (check.tested - check.failed) << " of " << check.tested
		<< " keys and buttons do what the settings say\n";
	out << "Mock console:    " << (wire_check.tested - wire_check.failed) << " of " << wire_check.tested
		<< " arrive correctly at the mock console\n";
	out.flush();
}

} // namespace

int KbmRunTest(bool check_only)
{
	if(check_only)
	{
		KbmInput kbm;
		kbm.LoadSettings();
		const KbmCheckResult check = kbm.RunBindingCheck();
		const WireCheckResult wire_check = RunWireCheck(check, kbm.GetSettings());
		PrintCheck(kbm, check, wire_check);
		return (check.failed || wire_check.failed || !kbm.SettingsProblem().isEmpty()) ? 1 : 0;
	}
	KbmTestWindow window;
	window.show();
	return qApp->exec();
}
