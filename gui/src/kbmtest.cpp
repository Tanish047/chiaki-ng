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
#include "kbmmouse.h"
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

// Which controls are in use at the mock console, in the bits of kbm::ActiveMask, so that a
// press can be told to have arrived. Buttons go by name, through the same table as above.
uint32_t ConsoleActive(const kbm::ConsoleState &state)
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
	kbm::PadState pad;
	for(const auto &b : buttons)
	{
		if(state.buttons & b.console)
			pad.buttons |= kbm::TargetButtonBit(b.target);
	}
	pad.l2 = state.l2;
	pad.r2 = state.r2;
	pad.left_x = state.left_x;
	pad.left_y = state.left_y;
	pad.right_x = state.right_x;
	pad.right_y = state.right_y;
	pad.touch = state.touches[0].down || state.touches[1].down;
	return kbm::ActiveMask(pad);
}

// "R2 + left stick up + right stick": the controls in use at once, for the log. The right
// stick is named without its direction, because a moving mouse changes that all the time.
QString DescribeActive(uint32_t active)
{
	static const struct { uint32_t bit; const char *name; } names[] = {
		{ kbm::PAD_CROSS, "Cross" }, { kbm::PAD_CIRCLE, "Circle" }, { kbm::PAD_SQUARE, "Square" }, { kbm::PAD_TRIANGLE, "Triangle" },
		{ kbm::PAD_L1, "L1" }, { kbm::PAD_R1, "R1" }, { kbm::PAD_L3, "L3" }, { kbm::PAD_R3, "R3" },
		{ kbm::PAD_SHARE, "Create" }, { kbm::PAD_OPTIONS, "Options" }, { kbm::PAD_PS, "PS" }, { kbm::PAD_TOUCHPAD, "Touchpad" },
		{ kbm::PAD_DPAD_UP, "D-pad up" }, { kbm::PAD_DPAD_DOWN, "D-pad down" }, { kbm::PAD_DPAD_LEFT, "D-pad left" }, { kbm::PAD_DPAD_RIGHT, "D-pad right" },
		{ kbm::ACTIVE_L2, "L2" }, { kbm::ACTIVE_R2, "R2" },
		{ kbm::ACTIVE_LS_UP, "left stick up" }, { kbm::ACTIVE_LS_DOWN, "left stick down" },
		{ kbm::ACTIVE_LS_LEFT, "left stick left" }, { kbm::ACTIVE_LS_RIGHT, "left stick right" },
		{ kbm::ACTIVE_RS_LEFT | kbm::ACTIVE_RS_RIGHT | kbm::ACTIVE_RS_UP | kbm::ACTIVE_RS_DOWN, "right stick" },
		{ kbm::ACTIVE_TOUCH, "touchpad finger" },
	};
	QStringList parts;
	for(const auto &n : names)
	{
		if(active & n.bit)
			parts.append(QString::fromLatin1(n.name));
	}
	return parts.join(QStringLiteral(" + "));
}

QString Milliseconds(double ms)
{
	return QStringLiteral("%1 ms").arg(ms, 0, 'f', ms < 10.0 ? 2 : 1);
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
				if(captured && !TouchpadText().isEmpty())
					log.Line(TouchpadText());
				if(!captured && latency.Count() > logged_latency_count)
				{
					logged_latency_count = latency.Count();
					log.Line(QStringLiteral("latency so far: %1 presses timed; the last %2: average %3, slowest %4")
						.arg(latency.Count()).arg(latency.Kept()).arg(Milliseconds(latency.Average()), Milliseconds(latency.Slowest())));
				}
			});
			connect(kbm, &KbmInput::InputSeen, this, [this](const QString &name, const QString &does) {
				last_input = QStringLiteral("\"%1\" -> %2").arg(name, does);
				// Time the press: from the moment the program was handed it. This runs while
				// the key's own event is still being handled, before its state is sent.
				const kbm::Settings &s = kbm->GetSettings();
				const auto binding = s.bindings.find(name.toStdString());
				if(binding != s.bindings.end())
				{
					const double arrived_ms = NowMs() - static_cast<double>(kbm->EventAgeNs()) / 1e6;
					latency.Pressed(name.toStdString(), kbm::ActiveMask(kbm::ExpectedStateFor(binding->second, s)), arrived_ms);
					// once the key's own event has been handled: a press that put nothing
					// new on the controller is not timed (see NoteSent)
					QTimer::singleShot(0, this, [this]() { NoteSent(); });
				}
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
			ShowLatency();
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
				latency.Reset(); // the numbers of another line would be mixed in
				latency_rows.clear();
				ShowLatency();
				logged_latency_count = 0;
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
		double NowMs() const { return static_cast<double>(clock.nsecsElapsed()) / 1e6; }

		// What chiaki-ng found or did about a laptop touchpad when capture began; empty when
		// there is nothing to say (no touchpad in use, or a system that cannot tell).
		QString TouchpadText() const
		{
			switch(kbm->TouchpadKeys())
			{
				case KBM_TOUCHPAD_FREED:
					return QStringLiteral("Touchpad: its taps come through while keys are held. Windows' touchpad sensitivity is on \"Most sensitive\" while you play and goes back to yours when you stop.");
				case KBM_TOUCHPAD_FREE:
					return QStringLiteral("Touchpad: its taps come through while keys are held.");
				case KBM_TOUCHPAD_HELD_BACK:
					return QStringLiteral("Touchpad: Windows ignores its taps for a moment after each key press, so a shot may not fire while you walk. Set Touchpad sensitivity to \"Most sensitive\" in Windows' settings, or use a mouse.");
				case KBM_TOUCHPAD_WITH_MOUSE:
					return QStringLiteral("Touchpad: a mouse is attached, so the touchpad is left as Windows has it: its taps are ignored for a moment after each key press. To play on the touchpad, unplug the mouse.");
				default:
					return QString();
			}
		}

		// A window too small for the whole right-hand column shows whole blocks only, the
		// first ones first, so that no heading is left standing with nothing under it.
		// ends: where each block ends in text.
		QString WholeBlocks(const QString &text, const QList<int> &ends) const
		{
			const QWidget *column = live->parentWidget();
			if(ends.isEmpty() || !column || !live->isVisible() || column->height() <= live->y())
				return text;
			const int room = column->height() - live->y();
			const int width = qMax(100, live->width());
			const QFontMetrics metrics(live->font());
			for(int i = ends.size(); i-- > 1;)
			{
				QString part = text.left(ends[i]);
				while(part.endsWith(QLatin1Char('\n')))
					part.chop(1);
				if(metrics.boundingRect(QRect(0, 0, width, 100000), int(Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap), part).height() <= room)
					return part;
			}
			return text.left(ends[0]);
		}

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
			log.Line(QStringLiteral("\"together\" lines list everything in use at the mock console at one moment. \"latency\" lines time each press from the program being handed it to the mock console having it."));
		}

		// what StreamSession does with a new state: hand it to the feedback sender
		// What chiaki-ng is sending now, for the latency meter. A press that is not in it put
		// nothing new on the controller: D pressed while A is held leaves the stick in the
		// middle. It is shown and logged as cancelled, and not timed: the stick going right
		// later, when A is let go, is not the D press arriving.
		void NoteSent()
		{
			for(const std::string &left_out : latency.Sent(kbm::ActiveMask(kbm->GetPadState())))
			{
				const QString name = QString::fromStdString(left_out);
				AddLatencyRow(name, QStringLiteral("cancelled"));
				log.Line(QStringLiteral("latency: \"%1\" not timed: a key held against it cancelled it, so it put nothing new on the controller").arg(name));
			}
		}

		void AddLatencyRow(const QString &name, const QString &shown)
		{
			latency_rows.prepend(qMakePair(name, shown));
			while(latency_rows.size() > 5)
				latency_rows.removeLast();
			ShowLatency();
			text_stale = true;
		}

		QString LatencyNote() const
		{
			return line.delay_ms > 0 || line.loss_percent > 0
				? QStringLiteral("the worse test line is in these numbers")
				: QStringLiteral("this PC's part only: no network, PS5 or picture");
		}

		// the panel in the practice range, drawn large so that it is seen while playing
		void ShowLatency()
		{
			QString summary;
			if(latency.Count() > 0)
				summary = QStringLiteral("average %1, slowest %2 (last %3)\n").arg(Milliseconds(latency.Average()), Milliseconds(latency.Slowest())).arg(latency.Kept());
			// "cancelled" needs a word of explanation where it is shown
			bool cancelled = false;
			for(const QPair<QString, QString> &row : latency_rows)
				cancelled = cancelled || row.second == QStringLiteral("cancelled");
			game->SetLatency(latency_rows, summary + LatencyNote()
				+ (cancelled ? QStringLiteral("\ncancelled: pressed against the opposite key, so nothing new was sent and there is nothing to time") : QString()));
		}

		void SendState()
		{
			const ChiakiControllerState state = kbm->GetState();
			wanted = ConsoleStateFor(state);
			in_flight.push_back({ clock.elapsed(), wanted });
			if(in_flight.size() > 4000)
				in_flight.pop_front();
			NoteSent();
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
				// Several controls in use at once: one line each time the set changes. (Not
				// for the mouse alone: a moving mouse would fill the log.)
				const uint32_t active = ConsoleActive(console.State());
				const uint32_t right_stick = kbm::ACTIVE_RS_LEFT | kbm::ACTIVE_RS_RIGHT | kbm::ACTIVE_RS_UP | kbm::ACTIVE_RS_DOWN;
				const uint32_t without_mouse = active & ~right_stick;
				if(without_mouse != together_logged)
				{
					together_logged = without_mouse;
					int controls = (active & right_stick) ? 1 : 0;
					for(uint32_t bits = without_mouse; bits; bits &= bits - 1)
						controls++;
					if(without_mouse && controls >= 2)
						log.Line(QStringLiteral("together at the console: %1").arg(DescribeActive(active)));
				}
				// which presses have arrived with this packet, and how long each took
				for(const kbm::LatencyMeter::Arrival &arrival : latency.ConsoleHas(active, NowMs()))
				{
					const QString name = QString::fromStdString(arrival.name);
					AddLatencyRow(name, Milliseconds(arrival.ms));
					log.Line(QStringLiteral("latency: \"%1\" was at the mock console %2 after the program was handed it").arg(name, Milliseconds(arrival.ms)));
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
			QList<int> block_ends; // where each block of this column ends, for WholeBlocks
			const auto block_done = [&]() { out.flush(); block_ends.append(int(text.size())); };
			// the latency block comes first: it is what a small window must never leave out
			out << "LATENCY, KEY TO MOCK CONSOLE\n";
			if(latency_rows.isEmpty())
				out << "  press a key or a button\n";
			else
			{
				out << "  last press: \"" << latency_rows.first().first << "\"  " << latency_rows.first().second << "\n";
				if(latency.Count() > 0)
					out << QStringLiteral("  last %1: average %2, slowest %3\n").arg(latency.Kept()).arg(Milliseconds(latency.Average()), Milliseconds(latency.Slowest()));
			}
			out << "  (" << LatencyNote() << ")\n";

			block_done();
			out << "\nRECEIVED BY THE MOCK CONSOLE\n";
			out << "  " << DescribeConsoleState(got) << "\n";
			out << QStringLiteral("  left stick   x %1   y %2\n").arg(int(got.left_x), 6).arg(int(got.left_y), 6);
			out << QStringLiteral("  right stick  x %1   y %2\n").arg(int(got.right_x), 6).arg(int(got.right_y), 6);
			out << QStringLiteral("  L2 %1   R2 %2   (0 to 255)\n").arg(int(got.l2), 3).arg(int(got.r2), 3);

			// every key and button that is down at this moment, and what they make together
			block_done();
			out << "\nHELD NOW, ALL AT ONCE\n";
			const QStringList held = kbm->HeldInputs();
			if(!kbm->IsCaptured() || held.isEmpty())
				out << "  nothing\n";
			else
			{
				out << "  " << held.join(QStringLiteral(" + ")) << "\n";
				const std::string sends = kbm::DescribePadState(kbm->GetPadState());
				out << "  chiaki-ng sends: " << (sends.empty() ? QStringLiteral("nothing pressed") : QString::fromStdString(sends)) << "\n";
			}

			block_done();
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
			block_done();
			out << "\nLAST CHANGES AT THE CONSOLE (newest first)\n";
			const std::deque<std::string> &recent = console.RecentEvents();
			const size_t first = recent.size() > 3 ? recent.size() - 3 : 0;
			if(recent.empty())
				out << "  -\n";
			for(size_t i = recent.size(); i-- > first;)
				out << "  " << QString::fromStdString(recent[i]) << "\n";
			// the packet counts and then the bytes come last: a small window leaves the last blocks out
			block_done();
			out << "\nPACKETS\n";
			out << "  stick " << console.state_packets << "   button " << console.history_packets
				<< "   changes " << console.events_applied << "\n";
			out << "  repeats " << console.repeats_ignored
				<< "   refused " << console.bad_packets << "   lost " << console.events_lost << "\n";
			block_done();
			out << "\nLAST PACKETS, BYTE BY BYTE\n";
			out << "  stick packet:\n" << Hex(console.LastStatePayload(), 14, QStringLiteral("    ")) << "\n";
			out << "  button packet:\n" << Hex(console.LastHistoryPayload(), 14, QStringLiteral("    ")) << "\n";
			block_done();
			live->setText(WholeBlocks(text, block_ends));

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
			if(kbm->IsCaptured() && !TouchpadText().isEmpty())
				r << TouchpadText() << "\n";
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
		kbm::LatencyMeter latency;           // every press, from the program being handed it to the mock console having it
		QList<QPair<QString, QString>> latency_rows; // the last few presses, newest first: name, and what to show for it
		int logged_latency_count = 0;
		uint32_t together_logged = 0;        // the controls in use (the mouse apart) at the last "together" line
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
