// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// A small game and a controller picture for testing keyboard and mouse play without a
// console. Both read nothing but what kbm::MockConsole has decoded from the packets it
// received (see kbmmockconsole.h): nothing here knows which key was pressed.

#ifndef CHIAKI_KBMMOCKGAME_H
#define CHIAKI_KBMMOCKGAME_H

#include "kbmmockconsole.h"

#include <QColor>
#include <QPointF>
#include <QList>
#include <QPair>
#include <QString>
#include <QVector>
#include <QWidget>

class QPainter;

/// A practice range. Left stick moves, right stick turns and aims, R2 fires, L2 aims, and
/// every other button and every touchpad swipe does something that can be seen.
///
/// Two views of the same range:
///   map view      from above. The right stick turns at a plain, even rate.
///   camera view   from behind the player, as in a third-person game. The right stick goes
///                 through a response like a console game's: a dead zone, a curve, a top
///                 turning speed, slower while aiming. This is the view for judging how
///                 aiming with the mouse feels. The numbers are typical ones, not those of
///                 any particular game.
class KbmMockGame : public QWidget
{
	Q_OBJECT

	public:
		explicit KbmMockGame(QWidget *parent = nullptr);

		void SetConsole(const kbm::MockConsole *mock_console) { console = mock_console; }
		/// One step of the game from the console's current state. The window's timer calls it.
		void Advance(double dt_s);

		void SetCameraView(bool on);
		bool CameraView() const { return camera_view; }

		/// The console's on-screen keyboard: a box that shows what has been typed so far.
		void SetConsoleKeyboard(bool open, const QString &text = QString());
		void ConsoleTextDone(const QString &text, bool accepted);

		/// Setting up a scene by hand: a target at a chosen spot and height, no targets at
		/// all, the view turned to a chosen direction. The tests use these to check that a
		/// shot hits exactly when the crosshair is on a target.
		void PlaceTargetAt(int index, const QPointF &where, double height);
		void ClearTargets();
		void LookAt(double heading_degrees, double pitch_degrees);
		int TargetCount() const { return targets.size(); }

		// what the game is doing, for the tests
		QPointF PlayerPosition() const { return pos; }
		double Heading() const { return heading; }         // degrees, 0 = up the map, clockwise
		double Pitch() const { return pitch; }             // degrees, up = positive (camera view)
		double AimDistance() const { return aim_distance; }
		int Shots() const { return shots; }
		int Hits() const { return hits; }
		int Weapon() const { return weapon; }
		int Item() const { return item; }
		bool Paused() const { return paused; }
		bool Crouched() const { return crouched; }
		bool Jumping() const { return jump_left > 0.0; }
		bool MapOpen() const { return map_open; }
		bool PhoneOpen() const { return phone_open; }
		bool Aiming() const { return aiming; }
		bool LookingBack() const { return looking_back; }
		QString LastAction() const { return last_action; }
		QString KeyboardText() const { return keyboard_text; }
		bool KeyboardOpen() const { return keyboard_open; }

		/// The latency panel in the top right corner: the last presses, newest first, each a
		/// name and what to show for it ("0.08 ms"), and one line under them. The newest is
		/// drawn large.
		void SetLatency(const QList<QPair<QString, QString>> &newest_first, const QString &summary);
		QList<QPair<QString, QString>> LatencyRows() const { return latency_rows; }
		QString LatencySummary() const { return latency_summary; }

	protected:
		void paintEvent(QPaintEvent *event) override;

	private:
		struct Shot { QPointF pos; QPointF velocity; double life; double travelled; double pitch; bool from_camera; };
		struct Target { QPointF pos; double height; double respawn; };
		struct Ring { QColor color; double age; };

		void Act(const QString &text, const QColor &color);
		void PlaceTarget(Target *target);
		void WatchTouchpad(const kbm::ConsoleState &pad);
		void PaintMap(QPainter &p);
		void PaintCamera(QPainter &p);
		void PaintOverlays(QPainter &p);

		const kbm::MockConsole *console = nullptr;
		uint32_t previous_buttons = 0;

		QPointF pos;
		double heading = 0.0;
		double pitch = -6.0;
		double aim_distance = 190.0;
		double jump_left = 0.0;
		double fire_cooldown = 0.0;
		double flash_left = 0.0;
		double home_left = 0.0;
		double action_left = 0.0;
		int shots = 0;
		int hits = 0;
		int weapon = 1;
		int item = 1;
		bool paused = false;
		bool crouched = false;
		bool map_open = false;
		bool phone_open = false;
		bool aiming = false;
		bool looking_back = false;
		bool camera_view = false;
		bool keyboard_open = false;
		QString keyboard_text;
		QString last_action;
		QColor last_action_color;
		QList<QPair<QString, QString>> latency_rows;
		QString latency_summary;
		QVector<Shot> shot_list;
		QVector<Target> targets;
		QVector<Ring> rings;
		quint32 random_state = 20261127;
		// a finger on the touchpad, per finger slot: where it went down and where it is now
		bool finger_down[2] = { false, false };
		uint8_t finger_id[2] = { 0, 0 };
		QPointF finger_first[2];
		QPointF finger_last[2];
};

/// A drawing of a controller that lights up what the mock console says is pressed.
class KbmPadView : public QWidget
{
	public:
		explicit KbmPadView(QWidget *parent = nullptr);
		void SetConsole(const kbm::MockConsole *mock_console) { console = mock_console; }

	protected:
		void paintEvent(QPaintEvent *event) override;

	private:
		const kbm::MockConsole *console = nullptr;
};

#endif // CHIAKI_KBMMOCKGAME_H
