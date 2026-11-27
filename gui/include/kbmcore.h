// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// Built-in keyboard and mouse play: settings and mapping maths.
//
// This file and kbmcore.cpp use only the C++ standard library, so the mapping can be
// compiled and tested on its own (see test/kbm_selftest.cpp). The Qt side lives in
// kbminput.h / kbminput.cpp.
//
// Stick convention inside this file: x right = +1, y up = +1. PadState holds the values
// in the units chiaki sends to the console (y down = positive).

#ifndef CHIAKI_KBMCORE_H
#define CHIAKI_KBMCORE_H

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace kbm
{

// Same bit values as ChiakiControllerButton (checked with static_assert in kbminput.cpp).
enum PadButton : uint32_t
{
	PAD_CROSS = 1u << 0,
	PAD_CIRCLE = 1u << 1,
	PAD_SQUARE = 1u << 2,
	PAD_TRIANGLE = 1u << 3,
	PAD_DPAD_LEFT = 1u << 4,
	PAD_DPAD_RIGHT = 1u << 5,
	PAD_DPAD_UP = 1u << 6,
	PAD_DPAD_DOWN = 1u << 7,
	PAD_L1 = 1u << 8,
	PAD_R1 = 1u << 9,
	PAD_L3 = 1u << 10,
	PAD_R3 = 1u << 11,
	PAD_OPTIONS = 1u << 12,
	PAD_SHARE = 1u << 13,
	PAD_TOUCHPAD = 1u << 14,
	PAD_PS = 1u << 15
};

// What a key or mouse button can be bound to (right-hand side of [bindings]).
enum class Target : uint8_t
{
	Cross, Circle, Square, Triangle,
	L1, R1, L2, R2, L3, R3,
	Share, Options, PS, Touchpad,
	DpadUp, DpadDown, DpadLeft, DpadRight,
	LsUp, LsDown, LsLeft, LsRight,
	RsUp, RsDown, RsLeft, RsRight,
	Walk,
	Soft,                                           // while held, L2 and R2 are pressed part of the way
	SwipeUp, SwipeDown, SwipeLeft, SwipeRight,      // a touchpad swipe, done once per press
	Count
};

// The DualSense touchpad, as chiaki-ng sends it: x 0 to 1919, y 0 to 1079 (0, 0 is top left).
const int TOUCHPAD_MAX_X = 1919;
const int TOUCHPAD_MAX_Y = 1079;
/// Where a swipe begins and ends on the touchpad. False when the target is not a swipe.
bool SwipePath(Target target, int *from_x, int *from_y, int *to_x, int *to_y);

const char *TargetName(Target target);
bool TargetFromName(const std::string &name, Target *out);
/// Bit in PadState::buttons for a digital button target, 0 for triggers, sticks and walk.
uint32_t TargetButtonBit(Target target);

/// Lower case, single spaces, and common other spellings ("lshift", "esc", "cmd") turned into
/// the names used in the settings file ("left shift", "escape", "left meta").
std::string NormaliseInputName(const std::string &name);
bool IsMouseInputName(const std::string &name);

struct MouseSettings
{
	double full_speed = 4000.0;   // mouse counts per second for full stick deflection
	double exponent = 0.7;        // <1 boosts slow movement, >1 damps it
	double anti_deadzone = 0.12;  // jump past the game's stick dead zone
	double smoothing_ms = 12.0;   // 0 = raw
	double stop_ms = 16.0;        // the stick centres this soon after the mouse stops
	double y_scale = 1.0;         // vertical speed relative to horizontal
	bool invert_y = false;
	double noise_floor = 15.0;    // counts per second ignored as jitter
	bool raw = true;              // macOS: read the mouse without pointer acceleration when possible
};

/// macOS reports the same mouse movement twice: by the mouse itself (GameController, no
/// pointer acceleration) and by the system (NSEvent, accelerated). This decides which of the
/// two is used, from what actually arrives: the system's until the mouse reports for itself,
/// then the mouse's; and the system's again when the mouse stays silent while the system
/// keeps reporting (a trackpad is being used, or the mouse's reports do not come through).
/// So movement is never lost because one source is silent.
class MouseSourceChooser
{
	public:
		enum { SILENT_LIMIT = 30 }; // system reports in a row without one from the mouse

		void Reset() { raw = false; unanswered = 0; }
		/// The mouse reported movement itself. It is always used.
		void DeviceMoved() { raw = true; unanswered = 0; }
		/// The system reported movement. True when this report must be used.
		bool SystemMoved()
		{
			if(raw && ++unanswered > SILENT_LIMIT)
				raw = false;
			return !raw;
		}
		/// True while the mouse's own reports are the movement.
		bool Raw() const { return raw; }

	private:
		bool raw = false;
		int unanswered = 0;
};

struct Settings
{
	bool enabled = true;
	int tick_hz = 250;
	bool click_to_capture = true;
	bool show_messages = true;
	double min_press_ms = 40.0;   // a shorter key press or click is held this long (0 = off)
	bool block_system_keys = true; // while captured: Windows key (Windows), Mission Control and the like (macOS) are off
	bool console_typing = false;  // ask the console to report its on-screen keyboard, so that the keyboard can type into it
	bool touchpad_with_keys = true; // Windows, laptop touchpad only: its taps are let through while keys are held
	double soft_scale = 0.5;      // how far L2 / R2 go while the "soft" key is held
	double ramp_ms = 0.0;         // time a trigger takes from released to full (0 = at once)
	double swipe_ms = 160.0;      // how long a touchpad swipe lasts
	std::string profile;          // the key set in use; empty = the default set
	std::vector<std::string> profiles; // the named key sets found in the file
	MouseSettings mouse;
	double walk_scale = 0.45;
	double pulse_ms = 70.0;
	/// action ("toggle_capture", "speed_up", ...) -> key names
	std::map<std::string, std::vector<std::string>> hotkeys;
	/// key or mouse input name -> what it presses
	std::map<std::string, std::vector<Target>> bindings;
	/// Things worth telling the user that do not stop the settings from loading.
	std::vector<std::string> warnings;
};

/// The text written to ps5_kbm_settings.toml when the file does not exist yet.
extern const char *const DEFAULT_SETTINGS_TEXT;
/// A line every file written by WriteSettingsText has, and no other file.
extern const char *const SETTINGS_SCREEN_MARK;

/// On a Mac, Control with the arrow keys belongs to Mission Control, so L3 is on the Option
/// key there ("left alt") instead of Left Ctrl. Call once at start on macOS.
void UseMacDefaults(bool on);
/// DEFAULT_SETTINGS_TEXT, or its Mac form after UseMacDefaults(true).
const char *DefaultSettingsText();

Settings DefaultSettings();

/// Reads settings text (the TOML subset used by ps5_kbm_settings.toml). Values missing from
/// the text keep their defaults. On a mistake returns false and puts a message with the line
/// number into *error; *out is then left as the defaults.
///
/// A file can hold named key sets for other games: [bindings.name] replaces the keys, and
/// [mouse.name], [movement.name], [triggers.name], [wheel.name] and [touchpad.name] replace
/// single values. The set named by profile under [general] is the one in use; use_profile,
/// when given, chooses another one (empty = the default set).
bool ParseSettings(const std::string &text, Settings *out, std::string *error, const std::string *use_profile = nullptr);

/// Returns text with full_speed and exponent under [mouse] replaced by the given values,
/// keeping every other line and comment as it is. With a profile they go under [mouse.profile].
std::string UpdateAimInSettingsText(const std::string &text, const MouseSettings &mouse, const std::string &profile = std::string());

/// Returns text with profile under [general] set to the given key set (empty = the default).
std::string SetProfileInSettingsText(const std::string &text, const std::string &profile);

/// A name a key set may have: lower-case letters, digits, - and _, at most 24 characters.
bool IsValidProfileName(const std::string &name);

/// The whole settings file written out again from complete key sets, for the settings
/// screen. sets[0] is the default set (its name is not used); [general] and [hotkeys] are
/// taken from it. active is the key set in use.
struct NamedSettings
{
	std::string name;
	Settings settings;
};
std::string WriteSettingsText(const std::vector<NamedSettings> &sets, const std::string &active);

/// Every hotkey action name ("toggle_capture", ...), in the order they are written.
std::vector<std::string> AllHotkeyActions();

/// Controller state in the units sent to the console.
struct PadState
{
	uint32_t buttons = 0; // PadButton bits
	uint8_t l2 = 0;
	uint8_t r2 = 0;
	int16_t left_x = 0;   // right = positive
	int16_t left_y = 0;   // down = positive
	int16_t right_x = 0;
	int16_t right_y = 0;
	bool touch = false;   // a finger is on the touchpad (during a swipe)
	uint8_t touch_id = 0; // a new number for every swipe
	uint16_t touch_x = 0;
	uint16_t touch_y = 0;

	bool operator==(const PadState &o) const
	{
		return buttons == o.buttons && l2 == o.l2 && r2 == o.r2
			&& left_x == o.left_x && left_y == o.left_y
			&& right_x == o.right_x && right_y == o.right_y
			&& touch == o.touch && (!touch || (touch_id == o.touch_id && touch_x == o.touch_x && touch_y == o.touch_y));
	}
	bool operator!=(const PadState &o) const { return !(*this == o); }
};

/// Mouse movement -> right stick.
///
/// A stick commands turn *speed*, a mouse reports *distance*. So mouse speed (counts per
/// second) is mapped to stick deflection:
///
///     deflection = anti_deadzone + (1 - anti_deadzone) * min(1, speed / full_speed) ^ exponent
///
/// When the mouse has been still for stop_ms the stick snaps back to centre, so the camera
/// does not keep drifting after you stop.
class MouseAim
{
	public:
		explicit MouseAim(const MouseSettings &settings = MouseSettings());

		void Feed(double dx, double dy);
		void Reset();
		/// Returns (rx, ry) with y up = positive, each within -1..1.
		std::pair<double, double> Update(double dt_s);

		const MouseSettings &GetSettings() const { return s; }
		void SpeedUp();
		void SpeedDown();
		void CurveUp();
		void CurveDown();

	private:
		MouseSettings s;
		double acc_x = 0.0, acc_y = 0.0;
		double vx = 0.0, vy = 0.0;
		double idle_s = 0.0;
};

/// Held keys and mouse buttons -> PadState.
class Mapper
{
	public:
		explicit Mapper(const Settings &settings);

		bool IsBound(const std::string &name) const;
		void InputDown(const std::string &name);
		/// A press shorter than min_press_ms stays down until it has been sent for that long,
		/// so a tap between two Ticks is never lost.
		void InputUp(const std::string &name);
		/// Momentary press, used for the mouse wheel.
		void Pulse(const std::string &name, double now_s);
		void FeedMouse(double dx, double dy) { aim.Feed(dx, dy); }
		void ReleaseAll();
		/// The state now. with_aim = false is a step for the keys and buttons alone, made the
		/// moment one of them changes: the mouse's part of the state stays as the last full
		/// step left it, and the next full step measures the mouse over the whole time since.
		PadState Tick(double dt_s, double now_s, bool with_aim = true);

		MouseAim &Aim() { return aim; }
		const std::vector<Target> *TargetsFor(const std::string &name) const;
		/// Every key and mouse button that is down now, by its settings-file name.
		const std::set<std::string> &Held() const { return held; }
		/// Stick values of the last Tick before rounding: lx, ly, rx, ry with y up = positive.
		const double *LastSticks() const { return last_sticks; }

	private:
		std::map<std::string, std::vector<Target>> bindings;
		MouseAim aim;
		double walk_scale;
		double pulse_s;
		std::set<std::string> held;
		std::set<std::string> unseen;                   // went down since the last Tick
		std::map<std::string, double> down_at;          // the Tick that first saw each held input
		std::vector<Target> tapped;                     // went down and up again since the last Tick
		std::vector<std::pair<Target, double>> pulses;  // pressed until the given time
		double min_press_s;
		double last_now_s = 0.0;
		double soft_scale;
		double ramp_s;
		double l2_level = 0.0, r2_level = 0.0;          // 0 to 1, where the triggers are now
		double swipe_s;
		std::vector<Target> swipes_waiting;             // swipes asked for and not begun yet
		bool swiping = false;
		Target swipe = Target::SwipeUp;
		double swipe_began_s = 0.0;
		uint8_t swipe_id = 0;
		uint8_t next_swipe_id = 0;
		void QueueSwipes(const std::vector<Target> &targets);
		double last_sticks[4] = { 0.0, 0.0, 0.0, 0.0 };
		std::pair<double, double> last_aim { 0.0, 0.0 }; // the mouse's part of the right stick at the last full step
		double aim_wait_s = 0.0;                         // time covered by keys-only steps since then
};

/// The state a single input should produce on its own, worked out from the settings alone
/// (a trigger at its final value, a swipe at its first point). Used by the self-tests to
/// check the mapper against the settings file.
PadState ExpectedStateFor(const std::vector<Target> &targets, const Settings &settings);

/// "Cross, R1" style text for display.
std::string DescribePadState(const PadState &state);

/// Which controls are in use in a state, one bit each: the sixteen buttons as in
/// PadState::buttons, then the two triggers, each stick direction and the touchpad finger.
/// Two states "press the same things" when their bits are the same, however far a trigger or
/// a stick has travelled.
enum ActiveBit : uint32_t
{
	ACTIVE_L2 = 1u << 16, ACTIVE_R2 = 1u << 17,
	ACTIVE_LS_LEFT = 1u << 18, ACTIVE_LS_RIGHT = 1u << 19, ACTIVE_LS_UP = 1u << 20, ACTIVE_LS_DOWN = 1u << 21,
	ACTIVE_RS_LEFT = 1u << 22, ACTIVE_RS_RIGHT = 1u << 23, ACTIVE_RS_UP = 1u << 24, ACTIVE_RS_DOWN = 1u << 25,
	ACTIVE_TOUCH = 1u << 26
};
uint32_t ActiveMask(const PadState &state);

/// Times every press: from the moment the program is handed a key or button to the moment
/// the console has what it presses. Pressed() is told what the input should make active (the
/// ActiveMask of ExpectedStateFor); ConsoleHas() is told what is active at the console after
/// each change there. A press whose controls are active already, or that never shows (A while
/// D is held cancels out), is not timed. All times are milliseconds on one clock.
class LatencyMeter
{
	public:
		enum { KEPT = 50 }; // the average and the slowest are over this many presses

		struct Arrival
		{
			std::string name;
			double ms = 0.0;
		};

		void Pressed(const std::string &name, uint32_t should_be_active, double now_ms);
		/// Call with what chiaki-ng is sending, each time that changes and before the console
		/// is asked. A press whose control is not in it is not timed: it put nothing new on
		/// the controller (D pressed while A is held leaves the stick in the middle), and its
		/// control showing up later, when A is let go, is not this press arriving. Returns
		/// the names of the presses left out that way.
		std::vector<std::string> Sent(uint32_t sent_active);
		/// Returns the presses that have arrived with this change, oldest first.
		std::vector<Arrival> ConsoleHas(uint32_t active, double now_ms);
		void Reset();

		int Count() const { return count; }                 // presses timed since Reset
		int Waiting() const { return static_cast<int>(waiting.size()); }
		const std::string &LastName() const { return last_name; }
		double Last() const { return last_ms; }
		double Average() const;                              // of the last KEPT
		double Slowest() const;                              // of the last KEPT
		int Kept() const { return static_cast<int>(recent.size()); }

	private:
		struct Press
		{
			std::string name;
			uint32_t mask;
			double at_ms;
			bool sent; // its control has been in what chiaki-ng sent
		};
		std::vector<Press> waiting;
		std::vector<double> recent;
		uint32_t console_active = 0;
		std::string last_name;
		double last_ms = 0.0;
		int count = 0;
};

} // namespace kbm

#endif // CHIAKI_KBMCORE_H
