// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "kbmmockgame.h"

#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>

#include <algorithm>
#include <cmath>

using kbm::ConsoleState;

namespace
{

const double PI = 3.14159265358979323846;
const double ARENA = 900.0;         // the range reaches from -ARENA to +ARENA both ways
const double MOVE_SPEED = 260.0;    // units per second at full stick
const double TURN_SPEED = 200.0;    // degrees per second at full stick
const double AIM_SPEED = 260.0;     // how fast the aim point moves in and out
const double AIM_MIN = 70.0;
const double AIM_MAX = 330.0;
const double SHOT_SPEED = 1100.0;
const double TARGET_RADIUS = 24.0;

// The camera view. The stick response is the kind a console game applies: nothing inside
// the dead zone, a curve that makes small pushes gentle, a top speed, slower while aiming.
// These are typical values, not taken from any particular game.
const double CAMERA_DEAD_ZONE = 0.12;
const double CAMERA_CURVE = 1.7;
const double CAMERA_YAW = 220.0;        // degrees per second at full stick
const double CAMERA_PITCH = 130.0;
const double CAMERA_AIM_SCALE = 0.55;   // while L2 is held
const double CAMERA_PITCH_LIMIT = 40.0;
// The camera circles a point just above the player's head, so the crosshair in the middle
// of the picture is a straight line from that point: where it points is where shots go.
const double CAMERA_BACK = 250.0;       // how far the camera sits from that point
const double CAMERA_LOWEST = 14.0;      // the camera never goes under the ground: it comes closer instead
const double PIVOT_HEIGHT = 104.0;
const double PLAYER_TALL = 64.0;
const double TARGET_LOWEST = 55.0;      // the middle of a target is between these heights
const double TARGET_HIGHEST = 135.0;
const double HIT_MARGIN = 3.0;          // a shot this close to the rim still counts
const double MUZZLE = 22.0;             // shots start this far in front of the player

const QColor BACKGROUND(0x14, 0x17, 0x1c);
const QColor GRID(0x25, 0x2b, 0x34);
const QColor BORDER(0x4d, 0xa3, 0xff);
const QColor PLAYER(0xe8, 0xee, 0xf7);
const QColor TARGET(0xff, 0x8a, 0x3d);
const QColor SHOT(0xff, 0xe0, 0x66);
const QColor DIM(0x8a, 0x94, 0xa6);
const QColor LIT(0x4d, 0xa3, 0xff);

double Stick(int16_t value)
{
	return value / 32767.0;
}

QPointF Forward(double heading_degrees)
{
	const double r = heading_degrees * PI / 180.0;
	return QPointF(std::sin(r), -std::cos(r));
}

QPointF Right(double heading_degrees)
{
	const double r = heading_degrees * PI / 180.0;
	return QPointF(std::cos(r), std::sin(r));
}

// what a console game makes of a stick value between -1 and 1
double GameResponse(double stick)
{
	const double size = qAbs(stick);
	if(size <= CAMERA_DEAD_ZONE)
		return 0.0;
	const double t = qMin(1.0, (size - CAMERA_DEAD_ZONE) / (1.0 - CAMERA_DEAD_ZONE));
	return (stick < 0.0 ? -1.0 : 1.0) * std::pow(t, CAMERA_CURVE);
}

// The camera of the camera view: behind the player, looking where the player looks.
struct Camera
{
	// placed on its circle around the point above the player
	void Orbit(const QPointF &player, double yaw_degrees, double pitch_degrees)
	{
		yaw = yaw_degrees;
		pitch = pitch_degrees;
		const double a = pitch * PI / 180.0;
		back = CAMERA_BACK;
		if(PIVOT_HEIGHT - std::sin(a) * back < CAMERA_LOWEST)
			back = (PIVOT_HEIGHT - CAMERA_LOWEST) / std::sin(a);
		pos = player - Forward(yaw) * (std::cos(a) * back);
		height = PIVOT_HEIGHT - std::sin(a) * back;
	}

	QPointF pos;
	double height;
	double back;    // how far from the point above the player it ended up
	double yaw;     // degrees, as the heading
	double pitch;   // degrees, up = positive
	double focal;
	QPointF centre; // of the picture

	// false when the point is behind the camera
	bool Project(const QPointF &world, double h, QPointF *screen, double *depth = nullptr) const
	{
		const QPointF d = world - pos;
		const QPointF f = Forward(yaw), r = Right(yaw);
		const double along = d.x() * f.x() + d.y() * f.y();
		const double side = d.x() * r.x() + d.y() * r.y();
		const double up = h - height;
		const double a = pitch * PI / 180.0;
		const double z = along * std::cos(a) + up * std::sin(a);
		const double y = -along * std::sin(a) + up * std::cos(a);
		if(z < 8.0)
			return false;
		*screen = QPointF(centre.x() + side * focal / z, centre.y() - y * focal / z);
		if(depth)
			*depth = z;
		return true;
	}

	void Line(QPainter &p, const QPointF &a, double ha, const QPointF &b, double hb) const
	{
		QPointF sa, sb;
		if(Project(a, ha, &sa) && Project(b, hb, &sb))
			p.drawLine(sa, sb);
	}
};

} // namespace

// --------------------------------------------------------------------------
// The game
// --------------------------------------------------------------------------
KbmMockGame::KbmMockGame(QWidget *parent) : QWidget(parent)
{
	setMinimumSize(420, 360);
	setAttribute(Qt::WA_OpaquePaintEvent);
	targets.resize(7);
	for(Target &target : targets)
		PlaceTarget(&target);
}

void KbmMockGame::PlaceTarget(Target *target)
{
	// a small generator of its own, so the range looks the same on every run
	auto next = [this]() {
		random_state = random_state * 1664525u + 1013904223u;
		return (random_state >> 8) / double(1u << 24);
	};
	for(int attempt = 0; attempt < 20; attempt++)
	{
		const QPointF p((next() * 2.0 - 1.0) * (ARENA - 80.0), (next() * 2.0 - 1.0) * (ARENA - 80.0));
		if(std::hypot(p.x() - pos.x(), p.y() - pos.y()) > 160.0)
		{
			target->pos = p;
			break;
		}
	}
	target->height = TARGET_LOWEST + next() * (TARGET_HIGHEST - TARGET_LOWEST);
	target->respawn = 0.0;
}

void KbmMockGame::PlaceTargetAt(int index, const QPointF &where, double height)
{
	if(index < 0 || index >= targets.size())
		return;
	targets[index].pos = where;
	targets[index].height = height;
	targets[index].respawn = 0.0;
	update();
}

void KbmMockGame::ClearTargets()
{
	// far outside the range, where nothing can reach them
	for(Target &target : targets)
	{
		target.pos = QPointF(ARENA * 40.0, ARENA * 40.0);
		target.respawn = 0.0;
	}
	update();
}

void KbmMockGame::LookAt(double heading_degrees, double pitch_degrees)
{
	heading = std::fmod(heading_degrees, 360.0);
	if(heading < 0.0)
		heading += 360.0;
	pitch = qBound(-CAMERA_PITCH_LIMIT, pitch_degrees, CAMERA_PITCH_LIMIT);
	update();
}

void KbmMockGame::SetLatency(const QList<QPair<QString, QString>> &newest_first, const QString &summary)
{
	if(latency_rows == newest_first && latency_summary == summary)
		return;
	latency_rows = newest_first;
	latency_summary = summary;
	update();
}

void KbmMockGame::Act(const QString &text, const QColor &color)
{
	last_action = text;
	last_action_color = color;
	action_left = 1.1;
	rings.append({ color, 0.0 });
}

void KbmMockGame::SetCameraView(bool on)
{
	camera_view = on;
	update();
}

void KbmMockGame::SetConsoleKeyboard(bool open, const QString &text)
{
	keyboard_open = open;
	keyboard_text = text;
	update();
}

void KbmMockGame::ConsoleTextDone(const QString &text, bool accepted)
{
	keyboard_open = false;
	keyboard_text.clear();
	Act(accepted ? tr("The console got the text: %1").arg(text) : tr("Text cancelled"), LIT);
	action_left = 4.0; // long enough to read
}

// A finger that went down, travelled and lifted is a swipe.
void KbmMockGame::WatchTouchpad(const ConsoleState &pad)
{
	for(int i = 0; i < 2; i++)
	{
		const kbm::ConsoleTouch &touch = pad.touches[i];
		const bool lifted = finger_down[i] && (!touch.down || touch.id != finger_id[i]);
		if(lifted)
		{
			finger_down[i] = false;
			const QPointF moved = finger_last[i] - finger_first[i];
			const QColor color(0xb3, 0x9d, 0xff);
			if(qAbs(moved.x()) >= 300.0 && qAbs(moved.x()) >= qAbs(moved.y()))
				Act(moved.x() > 0 ? tr("Touchpad swipe right") : tr("Touchpad swipe left"), color);
			else if(qAbs(moved.y()) >= 150.0)
				Act(moved.y() > 0 ? tr("Touchpad swipe down") : tr("Touchpad swipe up"), color);
		}
		if(touch.down)
		{
			const QPointF at(touch.x, touch.y);
			if(!finger_down[i])
			{
				finger_down[i] = true;
				finger_id[i] = touch.id;
				finger_first[i] = at;
			}
			finger_last[i] = at;
		}
	}
}

void KbmMockGame::Advance(double dt_s)
{
	if(!console)
		return;
	const double dt = qBound(0.0, dt_s, 0.1);
	const ConsoleState &pad = console->State();
	const uint32_t pressed = pad.buttons & ~previous_buttons; // buttons that went down since the last step
	previous_buttons = pad.buttons;

	// things that also work while paused
	if(pressed & kbm::CONSOLE_OPTIONS)
	{
		paused = !paused;
		Act(paused ? tr("Options: paused") : tr("Options: resumed"), DIM);
	}
	if(pressed & kbm::CONSOLE_CREATE)
	{
		flash_left = 0.3;
		Act(tr("Create: screenshot"), QColor(Qt::white));
	}
	if(pressed & kbm::CONSOLE_PS)
	{
		home_left = 1.3;
		Act(tr("PS: home"), LIT);
	}
	WatchTouchpad(pad);
	flash_left = qMax(0.0, flash_left - dt);
	home_left = qMax(0.0, home_left - dt);
	action_left = qMax(0.0, action_left - dt);
	for(int i = rings.size() - 1; i >= 0; i--)
	{
		rings[i].age += dt;
		if(rings[i].age > 0.6)
			rings.remove(i);
	}
	if(paused)
		return;

	// buttons
	if(pressed & kbm::CONSOLE_CROSS)
	{
		if(jump_left <= 0.0)
			jump_left = 0.45;
		Act(tr("Cross: jump"), QColor(0x7c, 0xb8, 0xff));
	}
	if(pressed & kbm::CONSOLE_SQUARE)
		Act(tr("Square"), QColor(0xf2, 0x8c, 0xd0));
	if(pressed & kbm::CONSOLE_CIRCLE)
		Act(tr("Circle"), QColor(0xff, 0x6b, 0x6b));
	if(pressed & kbm::CONSOLE_TRIANGLE)
		Act(tr("Triangle"), QColor(0x5f, 0xd6, 0x9b));
	if(pressed & kbm::CONSOLE_L1)
	{
		weapon = weapon <= 1 ? 4 : weapon - 1;
		Act(tr("L1: weapon %1").arg(weapon), DIM);
	}
	if(pressed & kbm::CONSOLE_R1)
	{
		weapon = weapon >= 4 ? 1 : weapon + 1;
		Act(tr("R1: weapon %1").arg(weapon), DIM);
	}
	if(pressed & kbm::CONSOLE_L3)
	{
		crouched = !crouched;
		Act(crouched ? tr("L3: crouch") : tr("L3: stand"), DIM);
	}
	if(pressed & kbm::CONSOLE_R3)
		Act(tr("R3: look back"), DIM);
	if(pressed & kbm::CONSOLE_TOUCHPAD)
	{
		map_open = !map_open;
		Act(map_open ? tr("Touchpad: map") : tr("Touchpad: map closed"), DIM);
	}
	if(pressed & kbm::CONSOLE_DPAD_LEFT)
	{
		item = item <= 1 ? 6 : item - 1;
		Act(tr("D-pad left: item %1").arg(item), DIM);
	}
	if(pressed & kbm::CONSOLE_DPAD_RIGHT)
	{
		item = item >= 6 ? 1 : item + 1;
		Act(tr("D-pad right: item %1").arg(item), DIM);
	}
	if(pressed & kbm::CONSOLE_DPAD_UP)
	{
		phone_open = true;
		Act(tr("D-pad up: phone"), DIM);
	}
	if(pressed & kbm::CONSOLE_DPAD_DOWN)
	{
		phone_open = false;
		Act(tr("D-pad down: phone away"), DIM);
	}
	looking_back = (pad.buttons & kbm::CONSOLE_R3) != 0;
	aiming = pad.l2 > 30;

	// right stick
	if(camera_view)
	{
		// as a console game would: dead zone, curve, top speed, slower while aiming
		const double scale = aiming ? CAMERA_AIM_SCALE : 1.0;
		heading += GameResponse(Stick(pad.right_x)) * CAMERA_YAW * scale * dt;
		pitch = qBound(-CAMERA_PITCH_LIMIT, pitch - GameResponse(Stick(pad.right_y)) * CAMERA_PITCH * scale * dt, CAMERA_PITCH_LIMIT);
	}
	else
	{
		// plainly: turn, and move the aim point in and out
		heading += Stick(pad.right_x) * TURN_SPEED * dt;
		aim_distance = qBound(AIM_MIN, aim_distance - Stick(pad.right_y) * AIM_SPEED * dt, AIM_MAX);
	}
	heading = std::fmod(heading, 360.0);
	if(heading < 0.0)
		heading += 360.0;

	// left stick: move, relative to where the player faces
	double speed = MOVE_SPEED;
	if(aiming)
		speed *= 0.5;
	if(crouched)
		speed *= 0.6;
	const QPointF move = Forward(heading) * -Stick(pad.left_y) + Right(heading) * Stick(pad.left_x);
	pos += move * speed * dt;
	pos.setX(qBound(-ARENA, pos.x(), ARENA));
	pos.setY(qBound(-ARENA, pos.y(), ARENA));
	jump_left = qMax(0.0, jump_left - dt);

	// R2: fire while held
	fire_cooldown = qMax(0.0, fire_cooldown - dt);
	if(pad.r2 > 30 && fire_cooldown <= 0.0)
	{
		fire_cooldown = 0.13;
		shots++;
		shot_list.append({ pos + Forward(heading) * MUZZLE, Forward(heading) * SHOT_SPEED, 0.85, 0.0, pitch, camera_view });
	}
	for(int i = shot_list.size() - 1; i >= 0; i--)
	{
		Shot &shot = shot_list[i];
		const double before = shot.travelled;
		shot.pos += shot.velocity * dt;
		shot.travelled += SHOT_SPEED * dt;
		shot.life -= dt;
		bool gone = shot.life <= 0.0 || qAbs(shot.pos.x()) > ARENA || qAbs(shot.pos.y()) > ARENA;
		for(Target &target : targets)
		{
			if(gone || target.respawn > 0.0)
				continue;
			if(shot.from_camera)
			{
				// In the camera view the shot follows the crosshair's line, up and down as
				// well. It hits when that line passes the middle of the target closer than
				// the target's radius: exactly when the crosshair was on the drawn disc.
				const QPointF dir = shot.velocity / SHOT_SPEED;
				const QPointF from = shot.pos - dir * (shot.travelled + MUZZLE);    // the player, when it fired
				const QPointF to = target.pos - from;
				const double along = to.x() * dir.x() + to.y() * dir.y();
				// only in the step in which the shot gets as far as the target
				if(along <= (before <= 0.0 ? 0.0 : before + MUZZLE) || along > shot.travelled + MUZZLE)
					continue;
				const double a = shot.pitch * PI / 180.0;
				const double side = to.x() * -dir.y() + to.y() * dir.x();
				const double up = target.height - PIVOT_HEIGHT;
				const double on_line = along * std::cos(a) + up * std::sin(a);
				const double off_x = along - on_line * std::cos(a);
				const double off_up = up - on_line * std::sin(a);
				if(on_line <= 0.0 || std::sqrt(off_x * off_x + off_up * off_up + side * side) > TARGET_RADIUS + HIT_MARGIN)
					continue;
			}
			else if(std::hypot(shot.pos.x() - target.pos.x(), shot.pos.y() - target.pos.y()) >= TARGET_RADIUS + 6.0)
				continue;
			hits++;
			target.respawn = 1.0;
			gone = true;
		}
		if(gone)
			shot_list.remove(i);
	}
	for(Target &target : targets)
	{
		if(target.respawn > 0.0)
		{
			target.respawn -= dt;
			if(target.respawn <= 0.0)
				PlaceTarget(&target);
		}
	}
}

void KbmMockGame::paintEvent(QPaintEvent *)
{
	QPainter p(this);
	p.setRenderHint(QPainter::Antialiasing);
	if(camera_view)
		PaintCamera(p);
	else
		PaintMap(p);
	PaintOverlays(p);
}

// The range from above, with the player in the middle.
void KbmMockGame::PaintMap(QPainter &p)
{
	p.fillRect(rect(), BACKGROUND);
	const QPointF centre(width() / 2.0, height() / 2.0);
	const double view_heading = looking_back ? heading + 180.0 : heading;

	p.save();
	p.translate(centre - pos);
	p.setPen(QPen(GRID, 1));
	for(double v = -ARENA; v <= ARENA + 0.5; v += 100.0)
	{
		p.drawLine(QPointF(v, -ARENA), QPointF(v, ARENA));
		p.drawLine(QPointF(-ARENA, v), QPointF(ARENA, v));
	}
	p.setPen(QPen(BORDER, 3));
	p.setBrush(Qt::NoBrush);
	p.drawRect(QRectF(-ARENA, -ARENA, 2 * ARENA, 2 * ARENA));

	for(const Target &target : targets)
	{
		if(target.respawn > 0.0)
			continue;
		p.setPen(QPen(TARGET, 3));
		p.setBrush(Qt::NoBrush);
		p.drawEllipse(target.pos, TARGET_RADIUS, TARGET_RADIUS);
		p.setBrush(TARGET);
		p.drawEllipse(target.pos, 7, 7);
	}
	p.setPen(Qt::NoPen);
	p.setBrush(SHOT);
	for(const Shot &shot : shot_list)
		p.drawEllipse(shot.pos, 4, 4);

	// aim: a line to the aim point, and a cone while L2 is held
	const QPointF aim_point = pos + Forward(view_heading) * aim_distance;
	if(aiming)
	{
		QPainterPath cone;
		cone.moveTo(pos);
		cone.lineTo(pos + Forward(view_heading - 9.0) * (aim_distance + 60.0));
		cone.lineTo(pos + Forward(view_heading + 9.0) * (aim_distance + 60.0));
		cone.closeSubpath();
		p.fillPath(cone, QColor(0x4d, 0xa3, 0xff, 50));
	}
	p.setPen(QPen(QColor(0xe8, 0xee, 0xf7, 90), 1, Qt::DashLine));
	p.drawLine(pos, aim_point);
	p.setPen(QPen(aiming ? LIT : PLAYER, 2));
	p.setBrush(Qt::NoBrush);
	p.drawEllipse(aim_point, 9, 9);
	p.drawLine(aim_point + QPointF(-14, 0), aim_point + QPointF(14, 0));
	p.drawLine(aim_point + QPointF(0, -14), aim_point + QPointF(0, 14));

	for(const Ring &ring : rings)
	{
		QColor c = ring.color;
		c.setAlphaF(qMax(0.0, 1.0 - ring.age / 0.6));
		p.setPen(QPen(c, 3));
		p.drawEllipse(pos, 26 + ring.age * 90.0, 26 + ring.age * 90.0);
	}

	// the player: an arrow that points where the right stick has turned it
	double scale = crouched ? 0.72 : 1.0;
	if(jump_left > 0.0)
	{
		const double t = 1.0 - jump_left / 0.45;
		const double lift = std::sin(t * PI);
		p.setPen(Qt::NoPen);
		p.setBrush(QColor(0, 0, 0, 90));
		p.drawEllipse(pos + QPointF(10 * lift, 14 * lift), 16, 16);
		scale *= 1.0 + 0.45 * lift;
	}
	p.save();
	p.translate(pos);
	p.rotate(view_heading);
	p.scale(scale, scale);
	p.setPen(QPen(BACKGROUND, 2));
	p.setBrush(PLAYER);
	p.drawEllipse(QPointF(0, 0), 17, 17);
	QPolygonF arrow;
	arrow << QPointF(0, -27) << QPointF(11, -8) << QPointF(-11, -8);
	p.setBrush(LIT);
	p.drawPolygon(arrow);
	p.restore();
	p.restore();
}

// The range from behind the player, as in a third-person game.
void KbmMockGame::PaintCamera(QPainter &p)
{
	const double view_heading = looking_back ? heading + 180.0 : heading;
	Camera camera;
	camera.Orbit(pos, view_heading, pitch);
	camera.focal = qMax(200.0, width() * 0.85);
	camera.centre = QPointF(width() / 2.0, height() / 2.0);

	// sky above the horizon, ground below
	const double horizon = camera.centre.y() + camera.focal * std::tan(pitch * PI / 180.0);
	p.fillRect(rect(), QColor(0x10, 0x13, 0x1a));
	p.fillRect(QRectF(0, horizon, width(), qMax(0.0, height() - horizon)), QColor(0x18, 0x1c, 0x23));

	// the ground grid, near the camera only
	p.setPen(QPen(QColor(0x2f, 0x37, 0x43), 1));
	const double reach = 1300.0;
	for(double v = -ARENA; v <= ARENA + 0.5; v += 100.0)
	{
		for(double w = -ARENA; w < ARENA - 0.5; w += 50.0)
		{
			const QPointF a1(v, w), b1(v, w + 50.0), a2(w, v), b2(w + 50.0, v);
			if(std::hypot(a1.x() - pos.x(), a1.y() - pos.y()) < reach)
				camera.Line(p, a1, 0, b1, 0);
			if(std::hypot(a2.x() - pos.x(), a2.y() - pos.y()) < reach)
				camera.Line(p, a2, 0, b2, 0);
		}
	}
	// the edge of the range: a low fence
	p.setPen(QPen(BORDER, 2));
	const QPointF corners[5] = { { -ARENA, -ARENA }, { ARENA, -ARENA }, { ARENA, ARENA }, { -ARENA, ARENA }, { -ARENA, -ARENA } };
	for(int side = 0; side < 4; side++)
	{
		for(int step = 0; step < 18; step++)
		{
			const QPointF a = corners[side] + (corners[side + 1] - corners[side]) * (step / 18.0);
			const QPointF b = corners[side] + (corners[side + 1] - corners[side]) * ((step + 1) / 18.0);
			camera.Line(p, a, 40, b, 40);
			camera.Line(p, a, 0, a, 40);
		}
	}

	// targets, far ones first
	QVector<const Target *> order;
	for(const Target &target : targets)
	{
		if(target.respawn <= 0.0)
			order.append(&target);
	}
	std::sort(order.begin(), order.end(), [&camera](const Target *a, const Target *b) {
		return std::hypot(a->pos.x() - camera.pos.x(), a->pos.y() - camera.pos.y()) > std::hypot(b->pos.x() - camera.pos.x(), b->pos.y() - camera.pos.y());
	});
	for(const Target *target : order)
	{
		QPointF middle, foot;
		double depth = 0.0;
		if(!camera.Project(target->pos, target->height, &middle, &depth) || !camera.Project(target->pos, 0, &foot))
			continue;
		const double radius = TARGET_RADIUS * camera.focal / depth;
		p.setPen(QPen(DIM, qMax(1.0, radius / 8.0)));
		p.drawLine(foot, middle + QPointF(0, radius));
		p.setPen(QPen(TARGET, qMax(1.5, radius / 7.0)));
		p.setBrush(QColor(0x14, 0x17, 0x1c));
		p.drawEllipse(middle, radius, radius);
		p.setPen(Qt::NoPen);
		p.setBrush(TARGET);
		p.drawEllipse(middle, radius * 0.3, radius * 0.3);
	}

	// shots: from the player towards where the crosshair pointed
	p.setPen(Qt::NoPen);
	p.setBrush(SHOT);
	for(const Shot &shot : shot_list)
	{
		// it leaves at the height of the player's hands and joins the crosshair's line
		const double line_height = PIVOT_HEIGHT + std::tan(shot.pitch * PI / 180.0) * (shot.travelled + MUZZLE);
		const double blend = qMin(1.0, shot.travelled / 220.0);
		QPointF at;
		double depth = 0.0;
		if(camera.Project(shot.pos, 48.0 + (line_height - 48.0) * blend, &at, &depth))
			p.drawEllipse(at, qMax(1.5, 5.0 * camera.focal / depth / 2.0), qMax(1.5, 5.0 * camera.focal / depth / 2.0));
	}

	// the player, seen from behind (from the front while looking back)
	double lift = 0.0;
	if(jump_left > 0.0)
		lift = std::sin((1.0 - jump_left / 0.45) * PI) * 38.0;
	const double tall = crouched ? PLAYER_TALL * 0.66 : PLAYER_TALL;
	QPointF feet, head, ground;
	double depth = 0.0;
	if(camera.Project(pos, lift, &feet, &depth) && camera.Project(pos, lift + tall, &head) && camera.Project(pos, 0, &ground))
	{
		const double unit = camera.focal / depth;
		p.setPen(Qt::NoPen);
		p.setBrush(QColor(0, 0, 0, 110));
		p.drawEllipse(ground, 20.0 * unit, 7.0 * unit);
		for(const Ring &ring : rings)
		{
			QColor c = ring.color;
			c.setAlphaF(qMax(0.0, 1.0 - ring.age / 0.6));
			p.setPen(QPen(c, 3));
			p.setBrush(Qt::NoBrush);
			p.drawEllipse(ground, (26 + ring.age * 90.0) * unit, (26 + ring.age * 90.0) * unit * 0.35);
		}
		const double half = 13.0 * unit;
		// seen through when the camera has come close, so it does not hide the range
		p.setOpacity(qBound(0.3, 0.3 + 0.7 * (camera.back - 110.0) / (CAMERA_BACK - 110.0), 1.0));
		p.setPen(QPen(BACKGROUND, 2));
		p.setBrush(aiming ? LIT : PLAYER);
		p.drawRoundedRect(QRectF(feet.x() - half, head.y() + half * 1.3, 2 * half, feet.y() - head.y() - half * 1.3), half * 0.6, half * 0.6);
		p.setBrush(PLAYER);
		p.drawEllipse(QPointF(head.x(), head.y() + half * 0.7), half * 0.8, half * 0.8);
		p.setOpacity(1.0);
	}

	// the crosshair stays in the middle: the world turns around it.
	// Drawn twice, dark under light, so it shows against anything.
	const QPointF c = camera.centre;
	const double gap = aiming ? 4.0 : 7.0;
	for(int pass = 0; pass < 2; pass++)
	{
		p.setPen(pass == 0 ? QPen(QColor(0, 0, 0, 200), 4, Qt::SolidLine, Qt::RoundCap) : QPen(aiming ? LIT : PLAYER, 2, Qt::SolidLine, Qt::RoundCap));
		p.setBrush(Qt::NoBrush);
		p.drawLine(c + QPointF(-gap - 9, 0), c + QPointF(-gap, 0));
		p.drawLine(c + QPointF(gap, 0), c + QPointF(gap + 9, 0));
		p.drawLine(c + QPointF(0, -gap - 9), c + QPointF(0, -gap));
		p.drawLine(c + QPointF(0, gap), c + QPointF(0, gap + 9));
		p.drawPoint(c);
	}
}

// What is drawn over either view: numbers, notes, map, pause, the console's keyboard.
void KbmMockGame::PaintOverlays(QPainter &p)
{
	const QPointF centre(width() / 2.0, height() / 2.0);
	QFont font = p.font();
	font.setPixelSize(15);
	p.setFont(font);
	p.setPen(PLAYER);
	p.drawText(QRectF(14, 10, width() - 28, 22), Qt::AlignLeft | Qt::AlignVCenter,
		tr("Hits %1    Shots %2    Weapon %3 of 4    Item %4 of 6").arg(hits).arg(shots).arg(weapon).arg(item));
	p.setPen(DIM);
	font.setPixelSize(12);
	p.setFont(font);
	p.drawText(QRectF(14, height() - 44, width() - 28, 36), Qt::AlignLeft | Qt::AlignBottom | Qt::TextWordWrap, camera_view
		? tr("Camera view: the right stick answers as in a console game (dead zone %1 %, up to %2 degrees a second, slower while L2 aims). Put the crosshair on a target and fire with R2.")
			.arg(qRound(CAMERA_DEAD_ZONE * 100)).arg(qRound(CAMERA_YAW))
		: tr("Map view: left stick moves, right stick turns and moves the aim point, R2 fires, L2 aims. Every other button shows up here too."));

	if(action_left > 0.0 && !last_action.isEmpty())
	{
		QColor c = last_action_color;
		c.setAlphaF(qMin(1.0, action_left / 0.4));
		font.setPixelSize(17);
		font.setBold(true);
		p.setFont(font);
		p.setPen(c);
		// in the camera view the figure stands under the middle: the note goes above the crosshair
		p.drawText(QRectF(0, camera_view ? centre.y() - 92 : centre.y() + 52, width(), 26), Qt::AlignHCenter | Qt::AlignVCenter, last_action);
		font.setBold(false);
	}

	if(phone_open)
	{
		const QRectF phone(width() - 96, height() - 190, 76, 140);
		p.setPen(QPen(PLAYER, 2));
		p.setBrush(QColor(0x23, 0x28, 0x30));
		p.drawRoundedRect(phone, 10, 10);
		font.setPixelSize(12);
		p.setFont(font);
		p.drawText(phone, Qt::AlignCenter, tr("Phone"));
	}
	if(map_open)
	{
		const double side = qMin(width(), height()) * 0.5;
		const QRectF map(centre.x() - side / 2, centre.y() - side / 2, side, side);
		p.setPen(QPen(BORDER, 2));
		p.setBrush(QColor(0x14, 0x17, 0x1c, 235));
		p.drawRect(map);
		auto to_map = [&map, side](const QPointF &world) {
			return QPointF(map.center().x() + world.x() / ARENA * side / 2, map.center().y() + world.y() / ARENA * side / 2);
		};
		p.setPen(Qt::NoPen);
		p.setBrush(TARGET);
		for(const Target &target : targets)
		{
			if(target.respawn <= 0.0)
				p.drawEllipse(to_map(target.pos), 4, 4);
		}
		p.setBrush(LIT);
		p.drawEllipse(to_map(pos), 6, 6);
		p.setPen(QPen(LIT, 2));
		p.drawLine(to_map(pos), to_map(pos) + Forward(heading) * 16.0);
		p.setPen(PLAYER);
		font.setPixelSize(12);
		p.setFont(font);
		p.drawText(QRectF(map.left(), map.top() - 20, side, 18), Qt::AlignLeft, tr("Map (touchpad)"));
	}
	if(keyboard_open)
	{
		// the console's on-screen keyboard, as far as it matters here: the text typed so far
		const QRectF box(width() * 0.15, height() * 0.62, width() * 0.7, 74);
		p.setPen(QPen(LIT, 2));
		p.setBrush(QColor(0x14, 0x17, 0x1c, 240));
		p.drawRoundedRect(box, 8, 8);
		font.setPixelSize(12);
		font.setBold(false);
		p.setFont(font);
		p.setPen(DIM);
		p.drawText(box.adjusted(12, 8, -12, -44), Qt::AlignLeft | Qt::AlignVCenter, tr("The console asks for text. Type; Enter sends, Esc cancels."));
		font.setPixelSize(18);
		p.setFont(font);
		p.setPen(PLAYER);
		p.drawText(box.adjusted(12, 30, -12, -8), Qt::AlignLeft | Qt::AlignVCenter,
			p.fontMetrics().elidedText(keyboard_text, Qt::ElideLeft, int(box.width()) - 40) + QStringLiteral("_"));
	}
	// The latency of the last presses, top right, where it cannot be missed: the newest
	// large, the ones before it under it. Below the place where the notes appear.
	{
		const double panel_w = qMin(290.0, width() - 24.0);
		const double x = width() - panel_w - 12.0;
		const double y = 58.0;
		const int rows = int(qMin(qsizetype(5), latency_rows.size()));
		const double rows_h = rows ? 36.0 + (rows - 1) * 20.0 : 24.0;
		QFont small = font;
		small.setBold(false);
		small.setPixelSize(12);
		const double summary_h = latency_summary.isEmpty() ? 0.0
			: QFontMetricsF(small).boundingRect(QRectF(0, 0, panel_w - 24, 1000), int(Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap), latency_summary).height() + 4.0;
		const double panel_h = 26.0 + rows_h + summary_h + 8.0;
		p.setPen(QPen(GRID, 1));
		p.setBrush(QColor(0x0d, 0x10, 0x14, 225));
		p.drawRoundedRect(QRectF(x, y, panel_w, panel_h), 8, 8);
		const QRectF inner(x + 12, y, panel_w - 24, panel_h);
		font.setBold(false);
		font.setPixelSize(11);
		p.setFont(font);
		p.setPen(DIM);
		p.drawText(QRectF(inner.left(), y + 6, inner.width(), 18), Qt::AlignLeft | Qt::AlignVCenter, tr("LATENCY, KEY TO MOCK CONSOLE"));
		double line = y + 26;
		if(rows == 0)
		{
			font.setPixelSize(14);
			p.setFont(font);
			p.setPen(PLAYER);
			p.drawText(QRectF(inner.left(), line, inner.width(), 24), Qt::AlignLeft | Qt::AlignVCenter, tr("press a key or a button"));
			line += 24;
		}
		for(int i = 0; i < rows; i++)
		{
			const bool newest = i == 0;
			const double row_h = newest ? 36.0 : 20.0;
			font.setPixelSize(newest ? 24 : 13);
			font.setBold(newest);
			p.setFont(font);
			p.setPen(newest ? PLAYER : DIM);
			const QFontMetricsF metrics(font);
			const double time_w = metrics.horizontalAdvance(latency_rows[i].second);
			p.drawText(QRectF(inner.left(), line, inner.width(), row_h), Qt::AlignRight | Qt::AlignVCenter, latency_rows[i].second);
			p.drawText(QRectF(inner.left(), line, inner.width() - time_w - 10, row_h), Qt::AlignLeft | Qt::AlignVCenter,
				metrics.elidedText(latency_rows[i].first, Qt::ElideRight, qMax(20.0, inner.width() - time_w - 10)));
			line += row_h;
		}
		if(!latency_summary.isEmpty())
		{
			font.setBold(false);
			font.setPixelSize(12);
			p.setFont(font);
			p.setPen(DIM);
			p.drawText(QRectF(inner.left(), line + 2, inner.width(), summary_h), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, latency_summary);
		}
		font.setBold(false);
	}

	if(paused)
	{
		p.fillRect(rect(), QColor(0, 0, 0, 150));
		font.setPixelSize(30);
		font.setBold(true);
		p.setFont(font);
		p.setPen(PLAYER);
		p.drawText(rect(), Qt::AlignCenter, tr("PAUSED"));
	}
	if(home_left > 0.0)
	{
		p.fillRect(QRectF(0, 0, width(), 46), QColor(0x4d, 0xa3, 0xff, 220));
		font.setPixelSize(17);
		font.setBold(true);
		p.setFont(font);
		p.setPen(Qt::white);
		p.drawText(QRectF(0, 0, width(), 46), Qt::AlignCenter, tr("PS button: home"));
	}
	if(flash_left > 0.0)
		p.fillRect(rect(), QColor(255, 255, 255, int(200 * flash_left / 0.3)));
}

// --------------------------------------------------------------------------
// The controller picture
// --------------------------------------------------------------------------
KbmPadView::KbmPadView(QWidget *parent) : QWidget(parent)
{
	setMinimumSize(300, 200);
}

void KbmPadView::paintEvent(QPaintEvent *)
{
	QPainter p(this);
	p.setRenderHint(QPainter::Antialiasing);
	p.fillRect(rect(), BACKGROUND);
	if(!console)
		return;
	const ConsoleState &pad = console->State();

	// drawn on a 300 x 200 sheet and scaled to the widget
	const double scale = qMin(width() / 300.0, height() / 200.0);
	p.translate((width() - 300 * scale) / 2, (height() - 200 * scale) / 2);
	p.scale(scale, scale);

	const QPen outline(DIM, 1.5);
	auto lit = [&pad](uint32_t button) { return (pad.buttons & button) != 0; };
	auto fill = [](bool on) { return on ? QBrush(LIT) : QBrush(QColor(0x23, 0x28, 0x30)); };

	// triggers and shoulder buttons
	QFont font = p.font();
	font.setPixelSize(10);
	p.setFont(font);
	for(int side = 0; side < 2; side++)
	{
		const double x = side == 0 ? 30 : 204;
		const uint8_t trigger = side == 0 ? pad.l2 : pad.r2;
		const QRectF trigger_rect(x, 6, 66, 14);
		p.setPen(outline);
		p.setBrush(fill(false));
		p.drawRoundedRect(trigger_rect, 4, 4);
		if(trigger)
		{
			p.setPen(Qt::NoPen);
			p.setBrush(LIT);
			p.drawRoundedRect(QRectF(x, 6, 66 * trigger / 255.0, 14), 4, 4);
		}
		p.setPen(trigger ? QColor(Qt::white) : DIM);
		p.drawText(trigger_rect, Qt::AlignCenter, side == 0 ? QStringLiteral("L2 %1").arg(trigger) : QStringLiteral("R2 %1").arg(trigger));
		const bool shoulder = lit(side == 0 ? kbm::CONSOLE_L1 : kbm::CONSOLE_R1);
		const QRectF shoulder_rect(x, 24, 66, 14);
		p.setPen(outline);
		p.setBrush(fill(shoulder));
		p.drawRoundedRect(shoulder_rect, 4, 4);
		p.setPen(shoulder ? QColor(Qt::white) : DIM);
		p.drawText(shoulder_rect, Qt::AlignCenter, side == 0 ? QStringLiteral("L1") : QStringLiteral("R1"));
	}

	// body
	p.setPen(outline);
	p.setBrush(QColor(0x1b, 0x1f, 0x26));
	p.drawRoundedRect(QRectF(14, 44, 272, 142), 40, 40);

	// touchpad, Create, Options
	const QRectF touchpad(110, 52, 80, 42);
	p.setBrush(fill(lit(kbm::CONSOLE_TOUCHPAD)));
	p.drawRoundedRect(touchpad, 6, 6);
	for(const kbm::ConsoleTouch &touch : pad.touches)
	{
		if(!touch.down)
			continue;
		p.setPen(Qt::NoPen);
		p.setBrush(Qt::white);
		p.drawEllipse(QPointF(touchpad.left() + touch.x / 1920.0 * touchpad.width(), touchpad.top() + touch.y / 1080.0 * touchpad.height()), 3, 3);
		p.setPen(outline);
	}
	p.setBrush(fill(lit(kbm::CONSOLE_CREATE)));
	p.drawRoundedRect(QRectF(94, 54, 10, 18), 4, 4);
	p.setBrush(fill(lit(kbm::CONSOLE_OPTIONS)));
	p.drawRoundedRect(QRectF(196, 54, 10, 18), 4, 4);

	// D-pad
	const QPointF dpad(62, 96);
	struct { uint32_t button; QRectF r; } arms[] = {
		{ kbm::CONSOLE_DPAD_UP, QRectF(dpad.x() - 8, dpad.y() - 26, 16, 20) },
		{ kbm::CONSOLE_DPAD_DOWN, QRectF(dpad.x() - 8, dpad.y() + 6, 16, 20) },
		{ kbm::CONSOLE_DPAD_LEFT, QRectF(dpad.x() - 26, dpad.y() - 8, 20, 16) },
		{ kbm::CONSOLE_DPAD_RIGHT, QRectF(dpad.x() + 6, dpad.y() - 8, 20, 16) },
	};
	for(const auto &arm : arms)
	{
		p.setBrush(fill(lit(arm.button)));
		p.drawRoundedRect(arm.r, 3, 3);
	}

	// the four shape buttons
	const QPointF face(238, 96);
	struct { uint32_t button; QPointF at; int shape; } faces[] = {
		{ kbm::CONSOLE_TRIANGLE, face + QPointF(0, -22), 0 },
		{ kbm::CONSOLE_CIRCLE, face + QPointF(22, 0), 1 },
		{ kbm::CONSOLE_CROSS, face + QPointF(0, 22), 2 },
		{ kbm::CONSOLE_SQUARE, face + QPointF(-22, 0), 3 },
	};
	for(const auto &f : faces)
	{
		const bool on = lit(f.button);
		p.setPen(outline);
		p.setBrush(fill(on));
		p.drawEllipse(f.at, 11, 11);
		p.setPen(QPen(on ? QColor(Qt::white) : DIM, 1.6));
		p.setBrush(Qt::NoBrush);
		switch(f.shape)
		{
			case 0:
			{
				QPolygonF triangle;
				triangle << f.at + QPointF(0, -6) << f.at + QPointF(6, 4.5) << f.at + QPointF(-6, 4.5);
				p.drawPolygon(triangle);
				break;
			}
			case 1:
				p.drawEllipse(f.at, 5.5, 5.5);
				break;
			case 2:
				p.drawLine(f.at + QPointF(-5, -5), f.at + QPointF(5, 5));
				p.drawLine(f.at + QPointF(-5, 5), f.at + QPointF(5, -5));
				break;
			default:
				p.drawRect(QRectF(f.at.x() - 5, f.at.y() - 5, 10, 10));
				break;
		}
	}

	// sticks: the knob sits where the console says the stick is; the ring lights for L3 / R3
	struct { QPointF at; int16_t x, y; uint32_t click; const char *label; } sticks[] = {
		{ QPointF(108, 142), pad.left_x, pad.left_y, kbm::CONSOLE_L3, "L" },
		{ QPointF(192, 142), pad.right_x, pad.right_y, kbm::CONSOLE_R3, "R" },
	};
	for(const auto &stick : sticks)
	{
		const bool click = lit(stick.click);
		p.setPen(QPen(click ? LIT : DIM, click ? 3 : 1.5));
		p.setBrush(QColor(0x23, 0x28, 0x30));
		p.drawEllipse(stick.at, 24, 24);
		const QPointF knob = stick.at + QPointF(Stick(stick.x) * 14.0, Stick(stick.y) * 14.0);
		const bool moved = stick.x != 0 || stick.y != 0;
		p.setPen(Qt::NoPen);
		p.setBrush(moved || click ? LIT : DIM);
		p.drawEllipse(knob, 10, 10);
		p.setPen(BACKGROUND);
		p.drawText(QRectF(knob.x() - 10, knob.y() - 10, 20, 20), Qt::AlignCenter, QString::fromLatin1(stick.label));
	}

	// PS button
	p.setPen(outline);
	p.setBrush(fill(lit(kbm::CONSOLE_PS)));
	p.drawEllipse(QPointF(150, 112), 8, 8);
}
