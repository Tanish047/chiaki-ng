// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// Self-test for the built-in keyboard and mouse mapping (gui/src/kbmcore.cpp).
// Needs only a C++17 compiler, no Qt and no console:
//
//     c++ -std=c++17 -I gui/include gui/src/kbmcore.cpp test/kbm_selftest.cpp -o kbm_selftest
//     ./kbm_selftest                              checks the built-in defaults
//     ./kbm_selftest ~/ps5_kbm_settings.toml      also checks every key in your own file

#include "kbmcore.h"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

using namespace kbm;

static int g_checks = 0;
static int g_failed = 0;

#define CHECK(cond, what) \
	do { \
		g_checks++; \
		if(!(cond)) { \
			g_failed++; \
			std::printf("FAIL  %s  (%s:%d)\n", what, __FILE__, __LINE__); \
		} \
	} while(0)

static bool Close(double a, double b, double tol = 1e-6)
{
	return std::fabs(a - b) <= tol;
}

static Settings TestSettings(double full_speed, double exponent, double anti_deadzone, double smoothing_ms,
		double stop_ms, double noise_floor, bool invert_y = false)
{
	Settings s = DefaultSettings();
	s.mouse.full_speed = full_speed;
	s.mouse.exponent = exponent;
	s.mouse.anti_deadzone = anti_deadzone;
	s.mouse.smoothing_ms = smoothing_ms;
	s.mouse.stop_ms = stop_ms;
	s.mouse.noise_floor = noise_floor;
	s.mouse.invert_y = invert_y;
	return s;
}

static void TestMapping()
{
	Settings s = TestSettings(1000, 1.0, 0.0, 0, 0, 1);
	s.walk_scale = 0.5;
	Mapper m(s);
	const PadState neutral;

	CHECK(m.Tick(0.004, 0.0) == neutral, "idle should be neutral");
	m.InputDown("w");
	PadState st = m.Tick(0.004, 0.0);
	CHECK(st.left_x == 0 && st.left_y == -32767, "W = full forward (up is negative on the wire)");
	m.InputDown("d");
	st = m.Tick(0.004, 0.0);
	CHECK(Close(std::hypot(m.LastSticks()[0], m.LastSticks()[1]), 1.0) && st.left_x > 0 && st.left_y < 0,
		"W+D = unit-length diagonal");
	m.InputDown("x");
	m.Tick(0.004, 0.0);
	CHECK(Close(std::hypot(m.LastSticks()[0], m.LastSticks()[1]), 0.5), "walk key scales the stick");
	m.InputDown("a");
	st = m.Tick(0.004, 0.0);
	CHECK(st.left_x == 0, "A+D cancel");
	m.ReleaseAll();
	CHECK(m.Tick(0.004, 0.0) == neutral, "ReleaseAll clears held keys");

	m.InputDown("mouse_left");
	m.InputDown("mouse_right");
	st = m.Tick(0.004, 0.5);
	CHECK(st.l2 == 255 && st.r2 == 255 && st.buttons == 0, "mouse buttons = triggers");
	m.Tick(0.004, 0.6);
	m.InputUp("mouse_left");
	st = m.Tick(0.004, 0.604);
	CHECK(st.l2 == 255 && st.r2 == 0, "releasing one mouse button releases only its trigger");
	m.ReleaseAll();

	m.InputDown("not a key");
	CHECK(m.Tick(0.004, 0.0) == neutral, "unbound keys do nothing");

	m.Pulse("wheel_up", 1.0);
	CHECK(m.Tick(0.004, 1.01).buttons & PAD_DPAD_LEFT, "wheel pulse presses");
	CHECK(!(m.Tick(0.004, 1.20).buttons & PAD_DPAD_LEFT), "wheel pulse expires");

	// a tap that starts and ends between two ticks must still reach the console
	{
		Mapper tap(DefaultSettings()); // min_press_ms = 40
		tap.Tick(0.004, 5.000);
		tap.InputDown("space");
		tap.InputUp("space");
		CHECK(tap.Tick(0.004, 5.004).buttons & PAD_SQUARE, "a tap shorter than a tick is pressed");
		CHECK(tap.Tick(0.004, 5.036).buttons & PAD_SQUARE, "and stays pressed for min_press_ms");
		CHECK(tap.Tick(0.004, 5.044).buttons == 0, "and is let go after it");
		// a 10 ms press is stretched to 40 ms as well
		tap.Tick(0.004, 5.100);
		tap.InputDown("space");
		CHECK(tap.Tick(0.004, 5.104).buttons & PAD_SQUARE, "short press: pressed");
		tap.Tick(0.004, 5.110);
		tap.InputUp("space");
		CHECK(tap.Tick(0.004, 5.114).buttons & PAD_SQUARE, "short press: held on after the release");
		CHECK(tap.Tick(0.004, 5.150).buttons == 0, "short press: let go 40 ms after it began");
		// a key held longer than that is let go at once, as before
		tap.InputDown("space");
		CHECK(tap.Tick(0.004, 6.000).buttons & PAD_SQUARE, "a held key is pressed");
		CHECK(tap.Tick(0.004, 6.200).buttons & PAD_SQUARE, "a held key stays pressed");
		tap.InputUp("space");
		CHECK(tap.Tick(0.004, 6.204).buttons == 0, "a held key is let go at once");
		// tap, then press again and hold: stays down, then lets go
		tap.InputDown("w");
		tap.InputUp("w");
		tap.InputDown("w");
		CHECK(tap.Tick(0.004, 7.000).left_y == -32767, "tap then hold: pressed");
		CHECK(tap.Tick(0.004, 7.500).left_y == -32767, "tap then hold: still pressed");
		tap.InputUp("w");
		CHECK(tap.Tick(0.004, 7.504).left_y == 0, "tap then hold: let go");
		// a release without a press, and a tap wiped by ReleaseAll, press nothing
		tap.InputUp("q");
		CHECK(tap.Tick(0.004, 8.000).buttons == 0, "a release without a press does nothing");
		tap.InputDown("q");
		tap.InputUp("q");
		tap.ReleaseAll();
		CHECK(tap.Tick(0.004, 8.004).buttons == 0, "ReleaseAll drops a tap that was waiting");
		// key repeat from the keyboard (down, down, down, up) is one press
		tap.InputDown("q");
		tap.Tick(0.004, 9.000);
		tap.InputDown("q");
		tap.Tick(0.004, 9.300);
		tap.InputUp("q");
		CHECK(tap.Tick(0.004, 9.304).buttons == 0, "repeated downs do not restart the hold time");

		// min_press_ms = 0: nothing is stretched, but a tap between two ticks still makes one state
		Settings off = DefaultSettings();
		off.min_press_ms = 0.0;
		Mapper raw(off);
		raw.Tick(0.004, 1.000);
		raw.InputDown("space");
		raw.InputUp("space");
		CHECK(raw.Tick(0.004, 1.004).buttons & PAD_SQUARE, "min_press_ms 0: a tap between ticks is in one state");
		CHECK(raw.Tick(0.004, 1.008).buttons == 0, "min_press_ms 0: and gone in the next");
		raw.InputDown("space");
		raw.Tick(0.004, 1.012);
		raw.InputUp("space");
		CHECK(raw.Tick(0.004, 1.016).buttons == 0, "min_press_ms 0: a seen press is let go at once");
	}

	m.InputDown("left shift");
	m.InputDown("q");
	st = m.Tick(0.004, 2.0);
	CHECK(st.buttons == (PAD_CROSS | PAD_R1), "two keys held = both buttons");
	m.ReleaseAll();
}

static void TestAim()
{
	MouseAim aim(TestSettings(1000, 1.0, 0.0, 0, 0, 1).mouse);
	aim.Feed(2, 0); // 2 counts in 4 ms = 500/s = half of full_speed
	auto r = aim.Update(0.004);
	CHECK(Close(r.first, 0.5) && Close(r.second, 0.0), "mouse right = stick right, linear");
	aim.Feed(0, -2);
	r = aim.Update(0.004);
	CHECK(Close(r.first, 0.0) && Close(r.second, 0.5), "mouse up = stick up");
	aim.Feed(1000, 0);
	r = aim.Update(0.004);
	CHECK(Close(r.first, 1.0), "fast movement saturates at 1.0");
	r = aim.Update(0.004);
	CHECK(r.first == 0.0 && r.second == 0.0, "no movement = centred");

	MouseAim aim2(TestSettings(1000, 1.0, 0.2, 0, 0, 1).mouse);
	aim2.Feed(0.04, 0);
	r = aim2.Update(0.004);
	CHECK(r.first > 0.2 && r.first < 0.22, "anti-deadzone lifts small movement past the dead zone");

	MouseAim aim3(TestSettings(1000, 1.0, 0.0, 20, 14, 1).mouse);
	aim3.Feed(4, 0);
	const double first = aim3.Update(0.004).first;
	CHECK(first > 0 && first < 1.0, "smoothing ramps up");
	double seen[6];
	for(double &v : seen) // 24 ms without movement
		v = aim3.Update(0.004).first;
	CHECK(seen[0] > 0 && seen[2] > 0, "short gaps between mouse reports do not cut the aim");
	CHECK(seen[3] == 0.0 && seen[5] == 0.0, "the stick snaps to centre after stop_ms");
	aim3.Feed(4, 0);
	CHECK(aim3.Update(0.004).first > 0, "aim resumes immediately after a stop");

	// a late step, with the program held up while the mouse kept moving, is not a stop
	MouseAim late(TestSettings(1000, 1.0, 0.0, 12, 16, 1).mouse);
	for(int i = 0; i < 10; i++)
	{
		late.Feed(2, 0);
		late.Update(0.004);
	}
	CHECK(late.Update(0.030).first > 0, "one late step with nothing in it does not centre the stick");
	late.Feed(15, 0); // what the mouse did in the meantime is read now
	CHECK(late.Update(0.004).first > 0, "and the aim carries on when the waiting movement is read");
	late.Update(0.030);
	CHECK(late.Update(0.030).first == 0.0, "two steps in a row with nothing in them do centre it");

	MouseAim inv(TestSettings(1000, 1.0, 0.0, 0, 16, 1, true).mouse);
	inv.Feed(0, -2);
	CHECK(inv.Update(0.004).second < 0, "invert_y flips vertical");

	// through the mapper: mouse right and down -> right stick right and down (down = positive)
	Mapper m(TestSettings(1000, 1.0, 0.0, 0, 0, 1));
	m.FeedMouse(2, 2);
	PadState st = m.Tick(0.004, 0.0);
	CHECK(st.right_x > 0 && st.right_y > 0 && st.right_x == st.right_y, "mouse down-right = stick down-right");
	m.FeedMouse(1000, 0);
	st = m.Tick(0.004, 0.0);
	CHECK(st.right_x == 32767 && st.right_y == 0, "fast mouse = full right stick");

	MouseAim keys(TestSettings(4000, 0.7, 0.12, 12, 16, 15).mouse);
	keys.SpeedUp();
	CHECK(Close(keys.GetSettings().full_speed, 3600.0), "speed up lowers full_speed by 10%");
	keys.SpeedDown();
	CHECK(Close(keys.GetSettings().full_speed, 4000.0), "speed down undoes speed up");
	keys.CurveUp();
	CHECK(Close(keys.GetSettings().exponent, 0.75), "curve up adds 0.05");
	for(int i = 0; i < 100; i++)
		keys.CurveDown();
	CHECK(Close(keys.GetSettings().exponent, 0.2), "curve stops at 0.2");
	for(int i = 0; i < 100; i++)
		keys.SpeedUp();
	CHECK(Close(keys.GetSettings().full_speed, 200.0), "speed stops at 200");
}

static void TestSettingsFile()
{
	Settings d = DefaultSettings();
	CHECK(d.enabled && d.tick_hz == 250 && d.click_to_capture && d.show_messages && d.min_press_ms == 40.0, "default [general]");
	{
		Settings m;
		std::string e;
		CHECK(ParseSettings("[general]\nmin_press_ms = 0\n", &m, &e) && m.min_press_ms == 0.0, "min_press_ms = 0 is read");
		CHECK(ParseSettings("[general]\nmin_press_ms = 9999\n", &m, &e) && m.min_press_ms == 500.0, "min_press_ms is capped at 500");
		CHECK(ParseSettings("[general]\nmin_press_ms = -5\n", &m, &e) && m.min_press_ms == 0.0, "a negative min_press_ms is 0");
		CHECK(ParseSettings("[general]\nenabled = true\n", &m, &e) && m.min_press_ms == 40.0, "a file without min_press_ms gets 40");
		CHECK(!ParseSettings("[general]\nmin_press_ms = \"soon\"\n", &m, &e), "min_press_ms must be a number");
	}
	CHECK(d.bindings.size() == 30, "30 default bindings");
	CHECK(d.hotkeys.size() == 8 && d.hotkeys["next_profile"] == std::vector<std::string>{ "f4" } && d.hotkeys["settings"] == std::vector<std::string>{ "f2" } && d.hotkeys["toggle_capture"] == std::vector<std::string>{ "f10" }, "default hotkeys");
	CHECK(Close(d.mouse.full_speed, 4000) && Close(d.mouse.exponent, 0.7) && Close(d.mouse.stop_ms, 16), "default [mouse]");
	CHECK(d.bindings["left shift"] == std::vector<Target>{ Target::Cross }, "quoted key with a space");
	CHECK(d.warnings.empty(), "defaults load without warnings");

	Settings s;
	std::string error;
	// a file from the standalone ps5_kbm script, with settings chiaki-ng has no use for
	const char *old_file =
		"\xEF\xBB\xBF# comment\r\n"
		"[general]\r\n"
		"pad = \"ds4\"   # \"x360\" is the fallback\r\n"
		"tick_hz = 125\r\n"
		"window_size = [600, 290]\r\n"
		"block_system_keys = true\r\n"
		"[mouse]\r\n"
		"full_speed = 2_500\r\n"
		"invert_y = true\r\n"
		"[hotkeys]\r\n"
		"toggle_capture = [\"F10\", \"Right Ctrl\"]\r\n"
		"quit = \"f12\"\r\n"
		"print_settings = \"f9\"\r\n"
		"[bindings]\r\n"
		"W = \"ls_up\"\r\n"
		"'Left Shift' = [\"cross\", \"walk\"]\r\n"
		"\"#\" = \"triangle\"   # a # inside quotes is a key, not a comment\r\n"
		"g = [\r\n"
		"  \"l2\",   # first\r\n"
		"  \"r2\",\r\n"
		"]\r\n"
		"lshift = \"circle\"\r\n";
	CHECK(ParseSettings(old_file, &s, &error), "a ps5_kbm file with a BOM, CRLF and extra keys loads");
	if(!error.empty())
		std::printf("      %s\n", error.c_str());
	CHECK(s.tick_hz == 125 && Close(s.mouse.full_speed, 2500) && s.mouse.invert_y, "values from the file are used");
	CHECK(Close(s.mouse.exponent, 0.7), "values missing from the file keep their default");
	CHECK(s.hotkeys["toggle_capture"] == (std::vector<std::string>{ "f10", "right ctrl" }), "hotkey list, names normalised");
	CHECK(s.hotkeys["save_settings"] == std::vector<std::string>{ "f9" } && !s.hotkeys.count("quit"), "old hotkey names");
	CHECK(s.hotkeys["speed_up"] == std::vector<std::string>{ "f6" }, "hotkeys not in the file keep their default");
	CHECK(s.bindings.size() == 4, "[bindings] in the file replaces the defaults");
	CHECK(s.bindings["w"] == std::vector<Target>{ Target::LsUp }, "key names are not case sensitive");
	CHECK(s.bindings["left shift"] == std::vector<Target>{ Target::Circle }, "lshift is another spelling of left shift; the later line wins");
	CHECK(s.bindings["#"] == std::vector<Target>{ Target::Triangle }, "# inside quotes");
	CHECK(s.bindings["g"] == (std::vector<Target>{ Target::L2, Target::R2 }), "list over several lines");

	CHECK(!ParseSettings("[bindings]\nw = \"ls_up\"\nq = \"crss\"\n", &s, &error), "a wrong target is refused");
	CHECK(error.find("line 3") != std::string::npos && error.find("crss") != std::string::npos, "the message names the line and the word");
	CHECK(s.bindings.size() == 30, "after a mistake the defaults are used");
	CHECK(!ParseSettings("[mouse]\nfull_speed = fast\n", &s, &error) && error.find("line 2") != std::string::npos, "text where a number belongs");
	CHECK(!ParseSettings("[mouse]\nfull_speed = \"4000\"\n", &s, &error) && error.find("must be a number") != std::string::npos, "quoted number");
	CHECK(!ParseSettings("[general]\nenabled = 1\n", &s, &error) && error.find("true or false") != std::string::npos, "number where true/false belongs");
	CHECK(!ParseSettings("[bindings]\nw = \"ls_up\n", &s, &error) && error.find("line 2") != std::string::npos, "unclosed quote");
	CHECK(!ParseSettings("w = \"ls_up\"\n", &s, &error), "a value outside any section");
	CHECK(!ParseSettings("[bindings\n", &s, &error), "broken section header");
	CHECK(!ParseSettings("[bindings]\nw \"ls_up\"\n", &s, &error), "missing =");
	CHECK(ParseSettings("", &s, &error) && s.bindings.size() == 30, "an empty file = defaults");
	CHECK(ParseSettings("[general]\nenabled = false\n", &s, &error) && !s.enabled, "enabled = false");
	CHECK(ParseSettings("[bindings]\n", &s, &error) && s.bindings.empty(), "an empty [bindings] unbinds everything");
	CHECK(ParseSettings("[hotkeys]\ntoggle_capture = \"\"\n", &s, &error) && s.hotkeys["toggle_capture"].empty(), "an empty hotkey switches it off");
	CHECK(ParseSettings("[hotkeys]\nspeed_up = \"w\"\n", &s, &error) && s.warnings.size() == 1, "a key that is both hotkey and binding is reported");
	CHECK(ParseSettings("[general]\ntick_hz = 100000\n[movement]\nwalk_scale = 7\n", &s, &error) && s.tick_hz == 1000 && Close(s.walk_scale, 1.0), "out-of-range values are limited");

	// saving the aim settings back into the file
	MouseSettings changed = d.mouse;
	changed.full_speed = 3240.4;
	changed.exponent = 0.85;
	const std::string saved = UpdateAimInSettingsText(DEFAULT_SETTINGS_TEXT, changed);
	CHECK(ParseSettings(saved, &s, &error) && Close(s.mouse.full_speed, 3240) && Close(s.mouse.exponent, 0.85), "saved aim settings read back");
	CHECK(saved.find("full_speed = 3240            # mouse counts per second") != std::string::npos, "the comment stays in its column");
	CHECK(saved.find("exponent = 0.85              # below 1 boosts") != std::string::npos, "a longer number takes space from the padding");
	CHECK(s.bindings.size() == 30 && Close(s.mouse.anti_deadzone, 0.12), "nothing else in the file changes");
	{
		std::string a = DEFAULT_SETTINGS_TEXT, b = saved;
		int differing = 0;
		std::istringstream as(a), bs(b);
		std::string al, bl;
		while(std::getline(as, al) && std::getline(bs, bl))
			differing += al != bl;
		CHECK(differing == 2, "exactly two lines differ after saving");
	}
	const std::string added = UpdateAimInSettingsText("[bindings]\nw = \"ls_up\"\n", changed);
	CHECK(ParseSettings(added, &s, &error) && Close(s.mouse.full_speed, 3240) && s.bindings.size() == 1, "a missing [mouse] section is added");
	const std::string partial = UpdateAimInSettingsText("[mouse]\nexponent=1.0#x\n[bindings]\nexponent = \"cross\"\n", changed);
	CHECK(ParseSettings(partial, &s, &error) && Close(s.mouse.exponent, 0.85) && Close(s.mouse.full_speed, 3240)
		&& s.bindings.count("exponent") == 1, "only the [mouse] section is touched");

	// line ends: Windows (CR LF), Unix (LF) and old Mac (CR) files all read the same way,
	// and saving keeps the file's own line ends and byte order mark
	CHECK(ParseSettings("[mouse]\rfull_speed = 2000\r[bindings]\rw = \"ls_up\"\r", &s, &error)
		&& Close(s.mouse.full_speed, 2000) && s.bindings.size() == 1, "a file with old Mac line ends");
	const std::string windows_file = "\xEF\xBB\xBF[mouse]\r\nfull_speed = 4000   # speed\r\nexponent = 0.7\r\n[bindings]\r\nw = \"ls_up\"\r\n";
	const std::string windows_saved = UpdateAimInSettingsText(windows_file, changed);
	CHECK(windows_saved == "\xEF\xBB\xBF[mouse]\r\nfull_speed = 3240   # speed\r\nexponent = 0.85\r\n[bindings]\r\nw = \"ls_up\"\r\n",
		"saving a Windows file changes the two numbers and nothing else");
	CHECK(!ParseSettings("[bindings]\nleft shift = \"cross\"\n", &s, &error) && error.find("needs quotes") != std::string::npos,
		"a key name with a space and no quotes gets a helpful message");

	CHECK(NormaliseInputName("  Left   Shift ") == "left shift" && NormaliseInputName("ESC") == "escape"
		&& NormaliseInputName("Cmd") == "left meta" && NormaliseInputName("mouse_left") == "mouse_left", "input name spellings");
	Target t;
	CHECK(TargetFromName(" Cross ", &t) && t == Target::Cross && !TargetFromName("x", &t), "target names");
	for(int i = 0; i < static_cast<int>(Target::Count); i++)
		CHECK(TargetFromName(TargetName(static_cast<Target>(i)), &t) && t == static_cast<Target>(i), "every target has a name");
}

/// Presses every input in the settings on its own and compares what the mapper would send
/// with what the settings say that input should do.

static bool SameSettings(const Settings &a, const Settings &b)
{
	return a.enabled == b.enabled && a.tick_hz == b.tick_hz && a.click_to_capture == b.click_to_capture
		&& a.show_messages == b.show_messages && Close(a.min_press_ms, b.min_press_ms) && a.block_system_keys == b.block_system_keys && a.console_typing == b.console_typing
		&& a.touchpad_with_keys == b.touchpad_with_keys
		&& Close(a.mouse.full_speed, b.mouse.full_speed) && Close(a.mouse.exponent, b.mouse.exponent)
		&& Close(a.mouse.anti_deadzone, b.mouse.anti_deadzone) && Close(a.mouse.smoothing_ms, b.mouse.smoothing_ms)
		&& Close(a.mouse.stop_ms, b.mouse.stop_ms) && Close(a.mouse.y_scale, b.mouse.y_scale) && a.mouse.invert_y == b.mouse.invert_y
		&& Close(a.mouse.noise_floor, b.mouse.noise_floor) && a.mouse.raw == b.mouse.raw
		&& Close(a.walk_scale, b.walk_scale) && Close(a.pulse_ms, b.pulse_ms) && Close(a.soft_scale, b.soft_scale)
		&& Close(a.ramp_ms, b.ramp_ms) && Close(a.swipe_ms, b.swipe_ms)
		&& a.hotkeys == b.hotkeys && a.bindings == b.bindings;
}

static void TestTriggersAndSwipes()
{
	Settings s = DefaultSettings();
	CHECK(Close(s.soft_scale, 0.5) && Close(s.ramp_ms, 0) && Close(s.swipe_ms, 160), "default [triggers] and [touchpad]");
	CHECK(s.bindings["x"] == (std::vector<Target>{ Target::Walk, Target::Soft }), "x is walk and soft");

	// half-pressed triggers
	{
		Mapper m(s);
		m.InputDown("mouse_left");
		CHECK(m.Tick(0.004, 1.0).r2 == 255, "trigger alone is fully pressed");
		m.InputDown("x");
		PadState st = m.Tick(0.004, 1.1);
		CHECK(st.r2 == 128 && st.l2 == 0, "with the soft key the trigger is half pressed");
		m.InputDown("mouse_right");
		st = m.Tick(0.004, 1.2);
		CHECK(st.r2 == 128 && st.l2 == 128, "both triggers half pressed");
		m.InputUp("x");
		st = m.Tick(0.004, 1.3);
		CHECK(st.r2 == 255 && st.l2 == 255, "soft key let go: full again");
		m.InputUp("mouse_left");
		m.InputUp("mouse_right");
		st = m.Tick(0.004, 1.4);
		CHECK(st.r2 == 0 && st.l2 == 0, "triggers released");
		m.InputDown("x");
		CHECK(m.Tick(0.004, 1.5) == PadState(), "the soft key alone presses nothing");

		Settings quarter = s;
		quarter.soft_scale = 0.25;
		Mapper q(quarter);
		q.InputDown("x");
		q.InputDown("mouse_left");
		CHECK(q.Tick(0.004, 1.0).r2 == 64, "soft_scale 0.25 = 64 of 255");
		PadState want = ExpectedStateFor({ Target::R2, Target::Soft }, quarter);
		CHECK(want.r2 == 64, "the expected state knows soft_scale");
	}
	// ramp: 200 ms from released to full, letting go at once
	{
		Settings ramp = s;
		ramp.ramp_ms = 200;
		Mapper m(ramp);
		m.Tick(0.004, 1.000);
		m.InputDown("mouse_left");
		uint8_t first = m.Tick(0.004, 1.004).r2;
		CHECK(first > 0 && first < 20, "ramp: starts low");
		uint8_t prev = first;
		bool rising = true;
		for(int i = 2; i <= 25; i++)
		{
			const uint8_t v = m.Tick(0.004, 1.0 + i * 0.004).r2;
			rising = rising && v >= prev;
			prev = v;
		}
		CHECK(rising && prev > 110 && prev < 145, "ramp: about half way after 100 ms");
		for(int i = 26; i <= 60; i++)
			prev = m.Tick(0.004, 1.0 + i * 0.004).r2;
		CHECK(prev == 255, "ramp: full after 200 ms");
		m.InputUp("mouse_left");
		CHECK(m.Tick(0.004, 1.3).r2 == 0, "ramp: letting go is at once");
		m.InputDown("x");
		m.InputDown("mouse_left");
		for(int i = 0; i < 100; i++)
			prev = m.Tick(0.004, 2.0 + i * 0.004).r2;
		CHECK(prev == 128, "ramp with the soft key stops at half");
		m.InputUp("x");
		prev = m.Tick(0.004, 2.5).r2;
		CHECK(prev > 128 && prev < 140, "soft key let go: the trigger carries on rising from half");
		m.ReleaseAll();
		CHECK(m.Tick(0.004, 2.6).r2 == 0, "ReleaseAll resets the ramp");
	}
	// touchpad swipes
	{
		int fx, fy, tx, ty;
		bool inside = true;
		for(Target t : { Target::SwipeUp, Target::SwipeDown, Target::SwipeLeft, Target::SwipeRight })
		{
			inside = inside && SwipePath(t, &fx, &fy, &tx, &ty) && fx >= 0 && fx <= TOUCHPAD_MAX_X && tx >= 0 && tx <= TOUCHPAD_MAX_X
				&& fy >= 0 && fy <= TOUCHPAD_MAX_Y && ty >= 0 && ty <= TOUCHPAD_MAX_Y && (fx != tx || fy != ty);
		}
		CHECK(inside && !SwipePath(Target::Cross, &fx, &fy, &tx, &ty), "swipe paths are on the touchpad");

		Mapper m(s);
		m.Tick(0.004, 1.000);
		m.InputDown("1"); // swipe_left
		PadState st = m.Tick(0.004, 1.004);
		CHECK(st.touch && st.touch_id == 0 && st.touch_x == 1460 && st.touch_y == 540 && st.buttons == 0, "swipe left: finger down on the right");
		st = m.Tick(0.004, 1.084);
		CHECK(st.touch && st.touch_id == 0 && st.touch_x == 960 && st.touch_y == 540, "swipe left: half way after 80 ms");
		st = m.Tick(0.004, 1.160);
		CHECK(st.touch && st.touch_x < 500 && st.touch_x >= 460, "swipe left: nearly there");
		st = m.Tick(0.004, 1.168);
		CHECK(!st.touch, "swipe left: finger lifted after swipe_ms");
		CHECK(!m.Tick(0.004, 1.5).touch, "holding the key does not swipe again");
		m.InputUp("1");
		CHECK(m.Tick(0.004, 1.6) == PadState(), "key released: nothing");

		m.InputDown("3"); // swipe_up
		st = m.Tick(0.004, 2.000);
		CHECK(st.touch && st.touch_id == 1 && st.touch_x == 960 && st.touch_y == 800, "the next swipe has a new id and starts at the bottom");
		m.InputUp("3");
		st = m.Tick(0.004, 2.080);
		CHECK(st.touch && st.touch_y == 540, "letting the key go does not cut the swipe short");
		CHECK(!m.Tick(0.004, 2.170).touch, "swipe up ends");

		// two swipes asked for at once play one after the other, with the finger up in between
		m.InputDown("2");
		m.InputDown("4");
		st = m.Tick(0.004, 3.000);
		CHECK(st.touch && st.touch_id == 2 && st.touch_x == 460, "first of two: swipe right");
		CHECK(!m.Tick(0.004, 3.170).touch, "first of two ends: one state with the finger up");
		st = m.Tick(0.004, 3.174);
		CHECK(st.touch && st.touch_id == 3 && st.touch_y == 280, "second of two: swipe down, with a new id");
		m.ReleaseAll();
		CHECK(!m.Tick(0.004, 3.2).touch, "ReleaseAll lifts the finger");
		CHECK(!m.Tick(0.004, 3.3).touch && !m.Tick(0.004, 3.4).touch, "and nothing is left waiting");

		// a tap shorter than a refresh still swipes; the wheel can swipe too
		m.InputDown("1");
		m.InputUp("1");
		CHECK(m.Tick(0.004, 4.0).touch, "a very short tap still swipes");
		m.ReleaseAll();
		Settings wheel = s;
		wheel.bindings["wheel_up"] = { Target::SwipeUp };
		Mapper w(wheel);
		w.Pulse("wheel_up", 1.0);
		CHECK(w.Tick(0.004, 1.0).touch, "a wheel notch can be a swipe");

		PadState want = ExpectedStateFor({ Target::SwipeRight }, s);
		CHECK(want.touch && want.touch_id == 0 && want.touch_x == 460 && want.touch_y == 540, "the expected state for a swipe is its first point");
	}
}

// Which report of a mouse movement is used on macOS.
static void TestMouseSource()
{
	MouseSourceChooser c;
	CHECK(!c.Raw() && c.SystemMoved(), "at first the system's movement is used");
	// the mouse reports for itself: its reports are used and the system's copies are left out
	c.DeviceMoved();
	CHECK(c.Raw(), "the first report from the mouse itself changes over");
	bool used = false;
	for(int i = 0; i < 1000; i++)
	{
		used = used || c.SystemMoved();
		c.DeviceMoved();
	}
	CHECK(!used && c.Raw(), "while the mouse keeps reporting, no system copy is used");
	// several system reports between two of the mouse's are still fine
	for(int i = 0; i < 100; i++)
	{
		for(int k = 0; k < MouseSourceChooser::SILENT_LIMIT; k++)
			used = used || c.SystemMoved();
		c.DeviceMoved();
	}
	CHECK(!used && c.Raw(), "up to the limit of system reports in a row changes nothing");
	// the mouse goes silent (a trackpad is used, or its reports stop coming): the system's
	// movement takes over, having left out no more than the limit
	int left_out = 0;
	while(!c.SystemMoved() && left_out < 1000)
		left_out++;
	CHECK(left_out == MouseSourceChooser::SILENT_LIMIT && !c.Raw(), "a silent mouse hands over to the system after the limit");
	CHECK(c.SystemMoved() && c.SystemMoved(), "and every report after that is used");
	// the mouse reports again: back at once
	c.DeviceMoved();
	CHECK(c.Raw() && !c.SystemMoved(), "the mouse reporting again takes over at once");
	c.Reset();
	CHECK(!c.Raw() && c.SystemMoved(), "Reset: the system's movement again");
	// reports that never come at all: nothing is ever left out
	MouseSourceChooser never;
	bool all = true;
	for(int i = 0; i < 500; i++)
		all = all && never.SystemMoved();
	CHECK(all, "with no mouse reporting for itself, every system report is used");
}

static void TestKeySets()
{
	const std::string file =
		"[general]\nprofile = \"\"\n"
		"[mouse]\nfull_speed = 4000\nexponent = 0.7\n"
		"[bindings]\nw = \"ls_up\"\nmouse_left = \"r2\"\n"
		"[bindings.driving]\nw = \"r2\"\ns = \"l2\"\na = \"ls_left\"\nd = \"ls_right\"\n"
		"[mouse.driving]\nfull_speed = 2500\n"
		"[triggers.driving]\nramp_ms = 250\n"
		"[movement.flying]\nwalk_scale = 0.2\n";
	Settings s;
	std::string error;
	CHECK(ParseSettings(file, &s, &error) && s.profile.empty(), "the default set is in use");
	CHECK(s.profiles == (std::vector<std::string>{ "driving", "flying" }), "the named key sets are found");
	CHECK(s.bindings.size() == 2 && Close(s.mouse.full_speed, 4000) && Close(s.ramp_ms, 0), "default set: its own keys and values");

	const std::string driving = "driving", flying = "flying", none, unknown = "sailing";
	CHECK(ParseSettings(file, &s, &error, &driving) && s.profile == "driving", "another set can be asked for");
	CHECK(s.bindings.size() == 4 && s.bindings["w"] == std::vector<Target>{ Target::R2 } && !s.bindings.count("mouse_left"), "driving: its key list replaces the default one");
	CHECK(Close(s.mouse.full_speed, 2500) && Close(s.mouse.exponent, 0.7) && Close(s.ramp_ms, 250), "driving: its values replace, the rest is inherited");
	CHECK(ParseSettings(file, &s, &error, &flying) && s.profile == "flying" && s.bindings.size() == 2 && Close(s.walk_scale, 0.2), "flying: no key list of its own, so the default keys");
	CHECK(ParseSettings(file, &s, &error, &unknown) && s.profile.empty() && !s.warnings.empty() && s.bindings.size() == 2, "an unknown set: the default keys and a note");

	std::string chosen = SetProfileInSettingsText(file, "driving");
	CHECK(ParseSettings(chosen, &s, &error) && s.profile == "driving" && Close(s.mouse.full_speed, 2500), "the chosen set is written to the file and read back");
	CHECK(chosen.find("[bindings.driving]\nw = \"r2\"\n") != std::string::npos, "nothing else in the file changes");
	CHECK(ParseSettings(chosen, &s, &error, &none) && s.profile.empty(), "an empty name asks for the default set");
	chosen = SetProfileInSettingsText(chosen, "");
	CHECK(ParseSettings(chosen, &s, &error) && s.profile.empty(), "back to the default set");
	chosen = SetProfileInSettingsText("[bindings]\nw = \"ls_up\"\n[mouse.fast]\nfull_speed = 1000\n", "fast");
	CHECK(ParseSettings(chosen, &s, &error) && s.profile == "fast" && Close(s.mouse.full_speed, 1000), "profile is added when the file has no [general]");
	CHECK(ParseSettings("[general]\nprofile = \"DEFAULT\"\n", &s, &error) && s.profile.empty(), "\"default\" means the default set");
	CHECK(!ParseSettings("[general]\nprofile = 3\n", &s, &error) && error.find("line 2") != std::string::npos, "profile must be a name");
	CHECK(ParseSettings("[bindings.My Game]\nw = \"ls_up\"\n", &s, &error) && s.profiles.empty() && !s.warnings.empty(), "a set name with a space is ignored with a note");
	CHECK(!ParseSettings("[general]\nprofile = \"driving\"\n[bindings.driving]\nw = \"crss\"\n", &s, &error) && error.find("line 4") != std::string::npos, "a mistake in the set in use is reported");
	CHECK(!ParseSettings("[bindings.driving]\nw = \"crss\"\n", &s, &error) && error.find("line 2") == 0, "a mistake in a set that is not in use is reported as well");
	CHECK(IsValidProfileName("gta-6_story") && !IsValidProfileName("") && !IsValidProfileName("GTA") && !IsValidProfileName("a b")
		&& !IsValidProfileName("a.b") && !IsValidProfileName(std::string(25, 'a')), "which set names are allowed");

	// F9 while a set is in use saves the aim under that set
	MouseSettings aim;
	aim.full_speed = 3100;
	aim.exponent = 0.9;
	std::string saved = UpdateAimInSettingsText(file, aim, "driving");
	CHECK(ParseSettings(saved, &s, &error, &driving) && Close(s.mouse.full_speed, 3100) && Close(s.mouse.exponent, 0.9), "aim saved under [mouse.driving]");
	CHECK(ParseSettings(saved, &s, &error, &none) && Close(s.mouse.full_speed, 4000) && Close(s.mouse.exponent, 0.7), "the default set keeps its aim");
	saved = UpdateAimInSettingsText(file, aim, "flying");
	CHECK(saved.find("[mouse.flying]") != std::string::npos && ParseSettings(saved, &s, &error, &flying) && Close(s.mouse.full_speed, 3100), "[mouse.name] is added when the set had none");

	// the settings screen writes the whole file from complete sets
	std::vector<NamedSettings> sets(3);
	sets[0].settings = DefaultSettings();
	sets[0].settings.block_system_keys = false;
	sets[0].settings.min_press_ms = 25;
	sets[0].settings.hotkeys["save_settings"] = {};
	sets[0].settings.hotkeys["toggle_capture"] = { "f10", "right ctrl" };
	sets[1].name = "driving";
	sets[1].settings = sets[0].settings;
	sets[1].settings.bindings.clear();
	sets[1].settings.bindings["w"] = { Target::R2 };
	sets[1].settings.bindings["left shift"] = { Target::Cross, Target::L1 };
	sets[1].settings.mouse.full_speed = 2222.5;
	sets[1].settings.mouse.invert_y = true;
	sets[1].settings.mouse.raw = false;
	sets[1].settings.ramp_ms = 180;
	sets[1].settings.soft_scale = 0.35;
	sets[2].name = "flying";
	sets[2].settings = sets[0].settings;
	sets[2].settings.walk_scale = 0.2;
	sets[2].settings.swipe_ms = 300;
	sets[2].settings.pulse_ms = 90;
	const std::string written = WriteSettingsText(sets, "flying");
	bool round_trip = ParseSettings(written, &s, &error) && s.profile == "flying" && SameSettings(s, sets[2].settings) && s.warnings.empty();
	round_trip = round_trip && ParseSettings(written, &s, &error, &driving) && SameSettings(s, sets[1].settings);
	round_trip = round_trip && ParseSettings(written, &s, &error, &none) && SameSettings(s, sets[0].settings);
	CHECK(round_trip, "a file written by the settings screen reads back the same, set by set");
	if(!round_trip)
		std::printf("%s\n%s\n", error.c_str(), written.c_str());
	CHECK(s.profiles == (std::vector<std::string>{ "driving", "flying" }), "the written file has both sets");
	CHECK(written.find("\"left shift\" = [\"cross\", \"l1\"]") != std::string::npos && written.find("\nw = \"r2\"\n") != std::string::npos, "key names with a space are quoted, lists are lists");
	CHECK(ParseSettings(WriteSettingsText(sets, "sailing"), &s, &error) && s.profile.empty(), "an unknown set in use becomes the default set");
	std::vector<NamedSettings> one(1);
	one[0].settings = DefaultSettings();
	CHECK(ParseSettings(WriteSettingsText(one, ""), &s, &error) && SameSettings(s, DefaultSettings()) && s.profiles.empty(), "the defaults written out read back as the defaults");
	CHECK(ParseSettings(WriteSettingsText({}, ""), &s, &error) && SameSettings(s, DefaultSettings()), "no sets at all: the default file");
	sets[1].name = "Bad Name";
	CHECK(ParseSettings(WriteSettingsText(sets, ""), &s, &error) && s.profiles == std::vector<std::string>{ "flying" }, "a set with a name that is not allowed is left out");

	// a mistake in a key set that is not in use is reported when the file is read, not when
	// the set is switched to in the middle of a game
	CHECK(!ParseSettings("[bindings]\nw = \"ls_up\"\n[bindings.driving]\nw = \"r22\"\n", &s, &error) && error.find("line 4") == 0, "a wrong target in an unused set: line number");
	CHECK(!ParseSettings("[mouse.driving]\nfull_speed = \"fast\"\n", &s, &error) && error.find("line 2") == 0, "a wrong value in an unused set: line number");
	CHECK(ParseSettings("[bindings.driving]\nw = \"r2\"\n[mouse.Bad Name]\nfull_speed = \"fast\"\n", &s, &error) && s.warnings.size() == 1, "a section with a name that is not allowed is ignored, mistakes and all");

	// switching the set in use rewrites the value whatever it looked like before
	{
		const std::string sets_text = "[bindings.driving]\nw = \"r2\"\n[bindings.on-foot]\nw = \"ls_up\"\n";
		const char *const before[] = {
			"[general]\nprofile = \"on-foot\"   # mine\n",
			"[general]\nprofile = \"some thing = odd # here\"   # mine\n",
			"[general]\nprofile = 'on-foot'\n",
			"[general]\n\"profile\" = \"on-foot\"\n",
			"[general]\n  profile=\"\"\n",
			"[general]\nprofile = \"a\\\"b\"\n",
			"[general]\nprofile = \"on-foot\"\nprofile = \"\"\n",
			"[general]\nenabled = true\n",
			"",
		};
		bool all = true;
		for(const char *start : before)
		{
			const std::string text = std::string(start) + sets_text;
			if(!ParseSettings(text, &s, &error))
				all = false;
			const std::string moved = SetProfileInSettingsText(text, "driving");
			if(!ParseSettings(moved, &s, &error) || s.profile != "driving" || s.bindings["w"] != std::vector<Target>{ Target::R2 } || !s.warnings.empty())
			{
				all = false;
				std::printf("switching failed: %s\n--- from ---\n%s--- to ---\n%s\n", error.c_str(), text.c_str(), moved.c_str());
			}
			const std::string back = SetProfileInSettingsText(moved, "");
			if(!ParseSettings(back, &s, &error) || !s.profile.empty() || s.bindings["w"] != std::vector<Target>{ Target::LsUp })
			{
				all = false;
				std::printf("switching back failed: %s\n--- from ---\n%s--- to ---\n%s\n", error.c_str(), moved.c_str(), back.c_str());
			}
		}
		CHECK(all, "the set in use is rewritten in every form the line can have");
		const std::string kept = SetProfileInSettingsText("[general]\nprofile = \"on-foot\"   # mine\n", "driving");
		CHECK(kept == "[general]\nprofile = \"driving\"   # mine\n", "the comment behind the value stays");
		// the aim values the same way, with the key in quotes
		MouseSettings aim;
		aim.full_speed = 1234;
		aim.exponent = 1.5;
		const std::string quoted_key = UpdateAimInSettingsText("[mouse]\n\"full_speed\" = 4000 # speed\n'exponent' = 0.7\n", aim);
		CHECK(ParseSettings(quoted_key, &s, &error) && Close(s.mouse.full_speed, 1234) && Close(s.mouse.exponent, 1.5)
			&& quoted_key.find("\"full_speed\" = 1234 # speed") != std::string::npos, "a key written in quotes is found and changed in place");
	}

	// any kind of blank between = and the value (found by the random-text test: a vertical tab)
	{
		MouseSettings aim;
		aim.full_speed = 1234;
		aim.exponent = 1.5;
		const std::string odd = UpdateAimInSettingsText("[mouse]\nfull_speed =\v4000 # speed\nexponent =\f\t 0.7\n", aim);
		CHECK(ParseSettings(odd, &s, &error) && Close(s.mouse.full_speed, 1234) && Close(s.mouse.exponent, 1.5), "a value behind an unusual blank is replaced, not doubled");
	}

	// general switches
	Settings d = DefaultSettings();
	CHECK(d.block_system_keys && d.mouse.raw && d.profile.empty() && d.profiles.empty(), "defaults: system keys blocked, raw mouse, default set");
	CHECK(!d.console_typing, "typing into the console's keyboard is off until it is asked for");
	CHECK(ParseSettings("[general]\nconsole_typing = true\n", &s, &error) && s.console_typing, "and can be switched on");
	CHECK(!ParseSettings("[general]\nconsole_typing = \"yes\"\n", &s, &error) && error.find("line 2") == 0, "with true or false only");
	{
		std::vector<NamedSettings> typing(1);
		typing[0].settings = DefaultSettings();
		typing[0].settings.console_typing = true;
		CHECK(ParseSettings(WriteSettingsText(typing, ""), &s, &error) && s.console_typing, "the settings screen writes it out");
	}
	CHECK(ParseSettings("[general]\nblock_system_keys = false\n[mouse]\nraw = false\n", &s, &error) && !s.block_system_keys && !s.mouse.raw, "both can be switched off");
	CHECK(AllHotkeyActions().size() == 8, "eight hotkey actions");
	// a laptop touchpad together with keys
	CHECK(d.touchpad_with_keys, "touchpad taps are let through while keys are held, unless switched off");
	CHECK(ParseSettings("[general]\ntouchpad_with_keys = false\n", &s, &error) && !s.touchpad_with_keys, "and it can be switched off");
	{
		std::vector<NamedSettings> pad(1);
		pad[0].settings = DefaultSettings();
		pad[0].settings.touchpad_with_keys = false;
		CHECK(ParseSettings(WriteSettingsText(pad, ""), &s, &error) && !s.touchpad_with_keys, "the settings screen writes it out");
		CHECK(ParseSettings(DefaultSettingsText(), &s, &error) && s.touchpad_with_keys, "the file written on first use has it on");
	}
}

// Several controls at once: what a game is played with. Walking, looking and firing are
// held together and must all be in the same state, and letting one go must leave the others.
static void TestTogether()
{
	Settings s = TestSettings(1000, 1.0, 0.0, 0, 0, 1);
	s.min_press_ms = 0;
	Mapper m(s);
	m.InputDown("w");
	m.InputDown("mouse_left");
	m.FeedMouse(4.0, 0.0);
	PadState p = m.Tick(0.004, 1.0);
	CHECK(p.left_y < -30000 && p.r2 == 255 && p.right_x > 30000, "walk + fire + look are all in one state");
	CHECK(ActiveMask(p) == (ACTIVE_LS_UP | ACTIVE_R2 | ACTIVE_RS_RIGHT), "and nothing else is");
	CHECK(m.Held().size() == 2 && m.Held().count("w") && m.Held().count("mouse_left"), "both inputs are reported as held");

	m.InputDown("d");
	m.InputDown("left shift");
	m.InputDown("mouse_right");
	m.InputDown("space");
	m.FeedMouse(0.0, -4.0);
	p = m.Tick(0.004, 1.004);
	CHECK(p.left_y < 0 && p.left_x > 0 && p.r2 == 255 && p.l2 == 255 && (p.buttons & PAD_CROSS) && (p.buttons & PAD_SQUARE) && p.right_y < 0,
		"six inputs at once: diagonal walk, both triggers, two buttons, looking up");
	CHECK(m.Held().size() == 6, "six inputs held");

	m.InputUp("mouse_left");
	p = m.Tick(0.004, 1.008);
	CHECK(p.r2 == 0 && p.l2 == 255 && p.left_y < 0 && p.left_x > 0 && (p.buttons & PAD_CROSS) && (p.buttons & PAD_SQUARE), "letting the shot go leaves everything else pressed");
	m.InputUp("w");
	p = m.Tick(0.004, 1.012);
	CHECK(p.left_y == 0 && p.left_x > 30000 && p.l2 == 255 && (p.buttons & PAD_CROSS), "letting W go leaves D, L2 and the buttons");
	m.InputDown("mouse_left");
	p = m.Tick(0.004, 1.016);
	CHECK(p.r2 == 255 && p.left_x > 30000, "firing again while still moving");
	m.ReleaseAll();
	CHECK(m.Tick(0.004, 2.0) == PadState() && m.Held().empty(), "everything let go");

	// every pair of keys from the default settings, held together: each must still do what
	// it does alone (keys that pull one stick opposite ways are the one exception)
	const Settings d = DefaultSettings();
	int pairs = 0, wrong = 0;
	for(const auto &a : d.bindings)
	{
		for(const auto &b : d.bindings)
		{
			if(a.first >= b.first || a.first.rfind("wheel", 0) == 0 || b.first.rfind("wheel", 0) == 0)
				continue;
			Settings at_once = d;
			at_once.ramp_ms = 0;
			const uint32_t one = ActiveMask(ExpectedStateFor(a.second, at_once));
			const uint32_t two = ActiveMask(ExpectedStateFor(b.second, at_once));
			const uint32_t sticks = ACTIVE_LS_LEFT | ACTIVE_LS_RIGHT | ACTIVE_LS_UP | ACTIVE_LS_DOWN | ACTIVE_RS_LEFT | ACTIVE_RS_RIGHT | ACTIVE_RS_UP | ACTIVE_RS_DOWN;
			if(((one | two) & sticks) && ((one & ACTIVE_LS_LEFT && two & ACTIVE_LS_RIGHT) || (one & ACTIVE_LS_RIGHT && two & ACTIVE_LS_LEFT)
				|| (one & ACTIVE_LS_UP && two & ACTIVE_LS_DOWN) || (one & ACTIVE_LS_DOWN && two & ACTIVE_LS_UP)))
				continue; // A with D, W with S: the stick is in the middle, as on a controller
			if((one & ACTIVE_TOUCH) && (two & ACTIVE_TOUCH))
				continue; // two swipes are done one after the other
			Mapper both(at_once);
			both.InputDown(a.first);
			both.InputDown(b.first);
			const uint32_t got = ActiveMask(both.Tick(0.004, 1.0));
			pairs++;
			if((got & (one | two)) != (one | two))
			{
				wrong++;
				std::printf("FAIL  \"%s\" + \"%s\" held together lose something\n", a.first.c_str(), b.first.c_str());
			}
		}
	}
	CHECK(pairs > 300 && wrong == 0, "every pair of default keys works held together");
}

// A step for the keys alone, made the moment a key changes, must not disturb the mouse: its
// speed is distance over the whole time since it was last measured.
static void TestKeysOnlyStep()
{
	Settings s = TestSettings(1000, 1.0, 0.0, 0, 50, 1);   // no smoothing: speed shows at once
	s.min_press_ms = 0;
	Mapper plain(s), split(s);
	// 2 counts in 4 ms = 500 counts a second = half deflection, however the 4 ms are cut up
	plain.FeedMouse(2.0, 0.0);
	const PadState want = plain.Tick(0.004, 1.004);
	split.FeedMouse(2.0, 0.0);
	split.InputDown("w");
	PadState key_step = split.Tick(0.0005, 1.0005, false);
	CHECK(key_step.left_y < -30000 && key_step.right_x == 0, "the key is in the state at once; the mouse is not measured yet");
	split.InputDown("mouse_left");
	key_step = split.Tick(0.0015, 1.002, false);
	CHECK(key_step.r2 == 255 && key_step.left_y < -30000 && key_step.right_x == 0, "a second key 1.5 ms later, the first still held");
	const PadState full = split.Tick(0.002, 1.004);
	CHECK(full.right_x == want.right_x && want.right_x > 16000 && want.right_x < 16800, "the mouse's speed is the same as without the key steps");
	CHECK(full.r2 == 255 && full.left_y < -30000, "and the keys are still there");
	// between full steps the mouse's part stays as it was
	split.FeedMouse(4.0, 0.0);
	key_step = split.Tick(0.001, 1.005, false);
	CHECK(key_step.right_x == full.right_x, "a keys-only step leaves the right stick where the mouse put it");
	const PadState next = split.Tick(0.003, 1.008);
	CHECK(next.right_x > 32000, "4 counts in 4 ms is full deflection at the next full step");
	// with the trigger travelling (ramp_ms), key steps and full steps add up to the same travel
	Settings ramp = s;
	ramp.ramp_ms = 100;
	Mapper a(ramp), b(ramp);
	a.InputDown("mouse_left");
	b.InputDown("mouse_left");
	a.Tick(0.010, 2.010);
	a.Tick(0.010, 2.020);
	b.Tick(0.004, 2.004, false);
	b.Tick(0.006, 2.010);
	b.Tick(0.003, 2.013, false);
	const PadState ramp_b = b.Tick(0.007, 2.020);
	const PadState ramp_a = a.Tick(0.0, 2.020);
	CHECK(ramp_a.r2 == ramp_b.r2 && ramp_a.r2 > 45 && ramp_a.r2 < 57, "a travelling trigger is as far after 20 ms either way");
	split.ReleaseAll();
	CHECK(split.Tick(0.004, 3.0, false) == PadState(), "letting everything go clears the mouse's part as well");
}

// The latency meter: a press is timed from when it is handed over to when the console shows it.
static void TestLatency()
{
	PadState fire;
	fire.r2 = 255;
	PadState walk;
	walk.left_y = -32767;
	CHECK(ActiveMask(PadState()) == 0 && ActiveMask(fire) == ACTIVE_R2 && ActiveMask(walk) == ACTIVE_LS_UP, "which controls are in use");
	PadState many;
	many.buttons = PAD_CROSS | PAD_PS;
	many.l2 = 1;
	many.right_x = -5;
	many.right_y = 5;
	many.touch = true;
	CHECK(ActiveMask(many) == (PAD_CROSS | PAD_PS | ACTIVE_L2 | ACTIVE_RS_LEFT | ACTIVE_RS_DOWN | ACTIVE_TOUCH), "buttons, a trigger, a stick and the touchpad together");

	LatencyMeter meter;
	CHECK(meter.Count() == 0 && meter.Kept() == 0 && Close(meter.Average(), 0) && Close(meter.Slowest(), 0), "nothing timed yet");
	meter.Pressed("w", ACTIVE_LS_UP, 100.0);
	CHECK(meter.Waiting() == 1 && meter.ConsoleHas(0, 100.5).empty(), "not there yet");
	std::vector<LatencyMeter::Arrival> got = meter.ConsoleHas(ACTIVE_LS_UP, 102.5);
	CHECK(got.size() == 1 && got[0].name == "w" && Close(got[0].ms, 2.5) && meter.Count() == 1 && meter.Waiting() == 0, "arrived 2.5 ms after the press");
	CHECK(meter.LastName() == "w" && Close(meter.Last(), 2.5), "and remembered as the last one");

	// fire while still walking: the walk is at the console already, only the shot is timed
	meter.Pressed("mouse_left", ACTIVE_R2, 200.0);
	got = meter.ConsoleHas(ACTIVE_LS_UP | ACTIVE_R2, 200.5);
	CHECK(got.size() == 1 && got[0].name == "mouse_left" && Close(got[0].ms, 0.5), "a second control arrives while the first is held");
	CHECK(Close(meter.Average(), 1.5) && Close(meter.Slowest(), 2.5) && meter.Kept() == 2, "average and slowest of the two");

	// a key whose control is in use already (two keys for the same button) is not timed
	meter.Pressed("up", ACTIVE_LS_UP, 300.0);
	CHECK(meter.Waiting() == 0, "nothing to wait for when the control is in use already");
	// a key that presses nothing by itself (walk, soft) is not timed
	meter.Pressed("x", 0, 300.0);
	CHECK(meter.Waiting() == 0, "nor for a key that presses nothing by itself");
	// two presses on their way together arrive in the order they were made
	meter.ConsoleHas(0, 400.0);
	meter.Pressed("space", PAD_SQUARE, 401.0);
	meter.Pressed("f", PAD_TRIANGLE, 402.0);
	meter.Pressed("space", PAD_SQUARE, 403.0);
	CHECK(meter.Waiting() == 2, "the same key again while it is on its way counts once");
	got = meter.ConsoleHas(PAD_SQUARE | PAD_TRIANGLE, 405.0);
	CHECK(got.size() == 2 && got[0].name == "space" && Close(got[0].ms, 4.0) && got[1].name == "f" && Close(got[1].ms, 3.0), "two presses arriving in one packet");
	// a press that never shows (A while D is held: the stick stays in the middle) is forgotten
	meter.Pressed("a", ACTIVE_LS_LEFT, 500.0);
	CHECK(meter.ConsoleHas(0, 600.0).empty() && meter.Waiting() == 1, "still waited for after 100 ms");
	CHECK(meter.ConsoleHas(0, 3600.0).empty() && meter.Waiting() == 0 && meter.Count() == 4, "and given up after three seconds, without being counted");
	// only the last 50 are kept for the average
	for(int i = 0; i < 60; i++)
	{
		meter.ConsoleHas(0, 10000.0 + i * 10);
		meter.Pressed("r", PAD_CIRCLE, 10001.0 + i * 10);
		meter.ConsoleHas(PAD_CIRCLE, 10002.0 + i * 10);
	}
	CHECK(meter.Kept() == LatencyMeter::KEPT && Close(meter.Average(), 1.0) && Close(meter.Slowest(), 1.0) && meter.Count() == 64, "the average is over the last fifty presses");
	meter.Reset();
	CHECK(meter.Count() == 0 && meter.Kept() == 0 && meter.Waiting() == 0 && meter.LastName().empty(), "and a reset starts again");

	// What is being sent decides whether a press is timed at all. D pressed while A is held:
	// the stick goes to the middle, D's own control is not in what is sent, so D is left out.
	// When A is let go 700 ms later and the stick goes right, that is not D arriving late.
	meter.ConsoleHas(ACTIVE_LS_LEFT, 1000.0);
	meter.Pressed("d", ACTIVE_LS_RIGHT, 1001.0);
	std::vector<std::string> left_out = meter.Sent(0);
	CHECK(left_out.size() == 1 && left_out[0] == "d" && meter.Waiting() == 0, "a press cancelled by the key held against it is left out");
	CHECK(meter.ConsoleHas(ACTIVE_LS_RIGHT, 1700.0).empty() && meter.Count() == 0, "and letting the other key go later is not timed as that press");
	// an ordinary press is in what is sent, stays, and is timed when the console has it
	meter.ConsoleHas(0, 2000.0);
	meter.Pressed("w", ACTIVE_LS_UP, 2001.0);
	CHECK(meter.Sent(ACTIVE_LS_UP).empty() && meter.Waiting() == 1, "a press that is in what is sent stays");
	got = meter.ConsoleHas(ACTIVE_LS_UP, 2001.5);
	CHECK(got.size() == 1 && got[0].name == "w" && Close(got[0].ms, 0.5), "and is timed as before");
	// on a slow line: sent, then taken back before it arrived (S pressed against W). It is
	// dropped without a word, and not timed when the control comes back.
	meter.ConsoleHas(0, 3000.0);
	meter.Pressed("w", ACTIVE_LS_UP, 3001.0);
	CHECK(meter.Sent(ACTIVE_LS_UP).empty(), "sent");
	CHECK(meter.Sent(0).empty() && meter.Waiting() == 0, "taken back before it arrived: dropped, and not reported as cancelled");
	CHECK(meter.ConsoleHas(ACTIVE_LS_UP, 3900.0).empty() && meter.Count() == 1, "its control coming back later is not timed");
	// two presses in one step, one cancelled and one not
	meter.ConsoleHas(ACTIVE_LS_LEFT, 4000.0);
	meter.Pressed("d", ACTIVE_LS_RIGHT, 4001.0);
	meter.Pressed("space", PAD_SQUARE, 4001.0);
	left_out = meter.Sent(PAD_SQUARE);
	CHECK(left_out.size() == 1 && left_out[0] == "d" && meter.Waiting() == 1, "only the cancelled one of two is left out");
}

static void CheckEveryBinding(const Settings &s, const char *label, bool print)
{
	int tested = 0, bad = 0;
	for(const auto &binding : s.bindings)
	{
		Mapper m(s);
		const bool wheel = binding.first == "wheel_up" || binding.first == "wheel_down";
		if(wheel)
			m.Pulse(binding.first, 1.0);
		else
			m.InputDown(binding.first);
		const PadState got = m.Tick(0.004, 1.0);
		const PadState want = ExpectedStateFor(binding.second, s);
		tested++;
		const bool ok = got == want;
		bad += !ok;
		if(print || !ok)
			std::printf("  %s  %-14s -> %s\n", ok ? "ok  " : "FAIL", ("\"" + binding.first + "\"").c_str(), DescribePadState(got).c_str());
		if(wheel)
			m.Tick(0.004, 1.0 + s.pulse_ms / 1000.0 + 0.05);
		else
			m.InputUp(binding.first);
		const PadState after = m.Tick(0.004, 2.0);
		if(after != PadState())
		{
			bad++;
			std::printf("  FAIL  \"%s\" stays pressed after release\n", binding.first.c_str());
		}
	}
	g_checks++;
	if(bad)
		g_failed++;
	std::printf("%s: %d of %d keys and buttons do what the settings say\n", label, tested - bad, tested);
}

int main(int argc, char **argv)
{
	TestMapping();
	TestAim();
	TestSettingsFile();
	TestTriggersAndSwipes();
	TestKeySets();
	TestMouseSource();
	TestTogether();
	TestKeysOnlyStep();
	TestLatency();
	CheckEveryBinding(DefaultSettings(), "built-in defaults", false);

	if(argc > 1)
	{
		std::ifstream in(argv[1], std::ios::binary);
		if(!in)
		{
			std::printf("Could not open %s\n", argv[1]);
			return 2;
		}
		std::stringstream buf;
		buf << in.rdbuf();
		Settings s;
		std::string error;
		if(!ParseSettings(buf.str(), &s, &error))
		{
			std::printf("%s has a mistake: %s\n", argv[1], error.c_str());
			return 2;
		}
		for(const std::string &warning : s.warnings)
			std::printf("note: %s\n", warning.c_str());
		CheckEveryBinding(s, argv[1], true);
	}

	std::printf("selftest: %d checks, %d failed\n", g_checks, g_failed);
	return g_failed ? 1 : 0;
}
