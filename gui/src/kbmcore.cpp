// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "kbmcore.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <sstream>

namespace kbm
{

// --------------------------------------------------------------------------
// Default settings. This text is written to ps5_kbm_settings.toml on first use.
// It keeps the format of the standalone ps5_kbm script, so one file works for both.
// --------------------------------------------------------------------------
const char *const DEFAULT_SETTINGS_TEXT = R"TOML(# Keyboard and mouse settings for chiaki-ng (built-in ps5_kbm).
# Open this file with a text editor, change a value, save, then start the stream again.
# Delete this file to get the defaults back.

[general]
enabled = true               # false switches built-in keyboard and mouse play off
tick_hz = 250                # how often the controller state is refreshed
click_to_capture = true      # clicking the game picture captures the mouse and keyboard
show_messages = true         # short on-screen notes when capture or the aim settings change
min_press_ms = 40            # a key press or click shorter than this is held this long, so that a
                             # game cannot miss a very quick tap (0 = off)
block_system_keys = true     # while playing, the Windows key (Windows) and Mission Control and
                             # similar shortcuts (Mac) are switched off, so they cannot interrupt
console_typing = false       # true: the stream asks the console to report its on-screen keyboard, and
                             # the keyboard then types into it (Enter sends, Esc cancels). Off by
                             # default: chiaki-ng itself keeps this part of the connection switched
                             # off, and it has not been tried with a console yet.
touchpad_with_keys = true    # Windows, playing on a laptop touchpad with no mouse attached: Windows
                             # ignores touchpad taps for a moment after every key press, so a shot
                             # would not fire while you walk. With true, that is switched off while
                             # you play ("Touchpad sensitivity: Most sensitive") and put back when
                             # you stop. Needs Windows 11 24H2 or later.
profile = ""                 # the key set in use: "" is the default set below. F4 switches while
                             # playing. See the end of this file for key sets for other games.

[mouse]
# A stick sets turn SPEED, so mouse speed is converted into stick deflection.
full_speed = 4000            # mouse counts per second for full deflection. Lower = faster aim. (F5 / F6 while playing)
exponent = 0.7               # below 1 boosts slow, precise movement; above 1 damps it. (F7 / F8 while playing)
anti_deadzone = 0.12         # skips the game's stick dead zone. Raise if small movements do nothing,
                             # lower if the camera creeps or jumps on tiny movements.
smoothing_ms = 12            # 0 = raw. Raise slightly if aim feels jittery.
stop_ms = 16                 # the camera stops this soon after the mouse stops
y_scale = 1.0                # vertical speed relative to horizontal
invert_y = false
noise_floor = 15             # counts per second ignored as jitter
raw = true                   # Mac: read the mouse without pointer acceleration when the system allows

[movement]
walk_scale = 0.45            # left-stick amount while the "walk" key is held

[triggers]
soft_scale = 0.5             # how far L2 / R2 are pressed while the "soft" key is held (0 to 1)
ramp_ms = 0                  # time a trigger takes from released to fully pressed; 0 = at once.
                             # For driving, 150 to 300 gives a gentler throttle and brake.

[wheel]
pulse_ms = 70                # how long one mouse-wheel notch holds its button

[touchpad]
swipe_ms = 160               # how long a touchpad swipe lasts

# One key, or a list such as ["f10", "right ctrl"]. On a Mac laptop hold Fn with the
# F keys (Fn+F10), or put another key here.
[hotkeys]
toggle_capture = "f10"
speed_down = "f5"
speed_up = "f6"
curve_down = "f7"
curve_up = "f8"
save_settings = "f9"
next_profile = "f4"
settings = "f2"

# Left side: a keyboard key ("w", "space", "left shift", "left ctrl", "left alt",
# "tab", "escape", "caps lock", "up", "f1", "1" ...) or one of
#   mouse_left mouse_middle mouse_right mouse_x1 mouse_x2 wheel_up wheel_down
# Right side: one target, or a list such as ["l2", "r2"]. Targets:
#   cross circle square triangle l1 r1 l2 r2 l3 r3 share options ps touchpad
#   dpad_up dpad_down dpad_left dpad_right
#   ls_up ls_down ls_left ls_right rs_up rs_down rs_left rs_right
#   walk                                   (hold: the left stick is pushed only part of the way)
#   soft                                   (hold: L2 and R2 are pressed only part of the way)
#   swipe_up swipe_down swipe_left swipe_right     (one swipe across the touchpad per press)
#
# These defaults follow GTA V's PC layout mapped to its PlayStation buttons.
# Check your game's controller layout screen and change what differs.
[bindings]
w = "ls_up"
s = "ls_down"
a = "ls_left"
d = "ls_right"
x = ["walk", "soft"]

mouse_left = "r2"
mouse_right = "l2"
mouse_middle = "r3"
wheel_up = "dpad_left"
wheel_down = "dpad_right"

"left shift" = "cross"
space = "square"
r = "circle"
f = "triangle"
q = "r1"
tab = "l1"
"left ctrl" = "l3"
c = "r3"

v = "touchpad"
1 = "swipe_left"
2 = "swipe_right"
3 = "swipe_up"
4 = "swipe_down"
escape = "options"
m = "share"
p = "ps"

up = "dpad_up"
down = "dpad_down"
left = "dpad_left"
right = "dpad_right"

# A key set for another game: copy the [bindings] list under a name of your own, such as
# [bindings.driving], and change what differs. Choose it with profile = "driving" at the top,
# with F4 while playing, or in the settings screen (F2). [mouse.driving], [movement.driving],
# [triggers.driving], [wheel.driving] and [touchpad.driving] may hold the values that differ
# for that game; everything not listed there is taken from the sections above.
)TOML";

// --------------------------------------------------------------------------
// Names
// --------------------------------------------------------------------------
namespace
{

const char *const TARGET_NAMES[static_cast<size_t>(Target::Count)] = {
	"cross", "circle", "square", "triangle",
	"l1", "r1", "l2", "r2", "l3", "r3",
	"share", "options", "ps", "touchpad",
	"dpad_up", "dpad_down", "dpad_left", "dpad_right",
	"ls_up", "ls_down", "ls_left", "ls_right",
	"rs_up", "rs_down", "rs_left", "rs_right",
	"walk",
	"soft",
	"swipe_up", "swipe_down", "swipe_left", "swipe_right",
};

const char *const MOUSE_INPUT_NAMES[] = {
	"mouse_left", "mouse_middle", "mouse_right", "mouse_x1", "mouse_x2", "wheel_up", "wheel_down",
};

const char *const HOTKEY_ACTIONS[] = {
	"toggle_capture", "speed_down", "speed_up", "curve_down", "curve_up", "save_settings",
	"next_profile", "settings",
};

// sections a named key set may have its own copy of: [mouse.name] and so on
const char *const PROFILE_SECTIONS[] = { "bindings", "mouse", "movement", "triggers", "wheel", "touchpad" };

struct Alias { const char *from; const char *to; };
const Alias INPUT_ALIASES[] = {
	{ "shift", "left shift" }, { "lshift", "left shift" }, { "rshift", "right shift" },
	{ "ctrl", "left ctrl" }, { "control", "left ctrl" }, { "lctrl", "left ctrl" },
	{ "left control", "left ctrl" }, { "rctrl", "right ctrl" }, { "right control", "right ctrl" },
	{ "alt", "left alt" }, { "lalt", "left alt" }, { "option", "left alt" },
	{ "left option", "left alt" }, { "ralt", "right alt" }, { "right option", "right alt" },
	{ "alt gr", "right alt" }, { "altgr", "right alt" },
	{ "meta", "left meta" }, { "cmd", "left meta" }, { "command", "left meta" },
	{ "left cmd", "left meta" }, { "left command", "left meta" }, { "win", "left meta" },
	{ "left win", "left meta" }, { "left windows", "left meta" }, { "left gui", "left meta" },
	{ "left super", "left meta" }, { "lgui", "left meta" },
	{ "right cmd", "right meta" }, { "right command", "right meta" }, { "right win", "right meta" },
	{ "right windows", "right meta" }, { "right gui", "right meta" }, { "right super", "right meta" },
	{ "rgui", "right meta" },
	{ "esc", "escape" }, { "spacebar", "space" }, { "capslock", "caps lock" },
	{ "pageup", "page up" }, { "pagedown", "page down" }, { "pgup", "page up" }, { "pgdn", "page down" },
	{ "del", "delete" }, { "ins", "insert" }, { "bksp", "backspace" },
	{ "num lock", "numlock" }, { "scrolllock", "scroll lock" }, { "printscreen", "print screen" },
	{ "break", "pause" },
};

std::string Trim(const std::string &s)
{
	size_t b = 0, e = s.size();
	while(b < e && std::isspace(static_cast<unsigned char>(s[b])))
		b++;
	while(e > b && std::isspace(static_cast<unsigned char>(s[e - 1])))
		e--;
	return s.substr(b, e - b);
}

std::string Lower(std::string s)
{
	for(char &c : s)
		c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
	return s;
}

double Clamp(double v, double lo, double hi)
{
	return v < lo ? lo : (v > hi ? hi : v);
}

void ClampUnit(double *x, double *y)
{
	const double n = std::hypot(*x, *y);
	if(n > 1.0)
	{
		*x /= n;
		*y /= n;
	}
}

int16_t Quantize(double v)
{
	return static_cast<int16_t>(std::lround(Clamp(v, -1.0, 1.0) * 32767.0));
}

std::string AllTargetNames()
{
	std::string out;
	for(const char *name : TARGET_NAMES)
	{
		if(!out.empty())
			out += " ";
		out += name;
	}
	return out;
}

} // namespace

const char *TargetName(Target target)
{
	const size_t i = static_cast<size_t>(target);
	return i < static_cast<size_t>(Target::Count) ? TARGET_NAMES[i] : "?";
}

bool TargetFromName(const std::string &name, Target *out)
{
	const std::string n = Lower(Trim(name));
	for(size_t i = 0; i < static_cast<size_t>(Target::Count); i++)
	{
		if(n == TARGET_NAMES[i])
		{
			if(out)
				*out = static_cast<Target>(i);
			return true;
		}
	}
	return false;
}

uint32_t TargetButtonBit(Target target)
{
	switch(target)
	{
		case Target::Cross: return PAD_CROSS;
		case Target::Circle: return PAD_CIRCLE;
		case Target::Square: return PAD_SQUARE;
		case Target::Triangle: return PAD_TRIANGLE;
		case Target::L1: return PAD_L1;
		case Target::R1: return PAD_R1;
		case Target::L3: return PAD_L3;
		case Target::R3: return PAD_R3;
		case Target::Share: return PAD_SHARE;
		case Target::Options: return PAD_OPTIONS;
		case Target::PS: return PAD_PS;
		case Target::Touchpad: return PAD_TOUCHPAD;
		case Target::DpadUp: return PAD_DPAD_UP;
		case Target::DpadDown: return PAD_DPAD_DOWN;
		case Target::DpadLeft: return PAD_DPAD_LEFT;
		case Target::DpadRight: return PAD_DPAD_RIGHT;
		default: return 0;
	}
}

bool SwipePath(Target target, int *from_x, int *from_y, int *to_x, int *to_y)
{
	// across the middle of the pad, well inside its edges
	const int cx = (TOUCHPAD_MAX_X + 1) / 2, cy = (TOUCHPAD_MAX_Y + 1) / 2;
	const int half_x = 500, half_y = 260;
	switch(target)
	{
		case Target::SwipeLeft:  *from_x = cx + half_x; *to_x = cx - half_x; *from_y = *to_y = cy; return true;
		case Target::SwipeRight: *from_x = cx - half_x; *to_x = cx + half_x; *from_y = *to_y = cy; return true;
		case Target::SwipeUp:    *from_y = cy + half_y; *to_y = cy - half_y; *from_x = *to_x = cx; return true;
		case Target::SwipeDown:  *from_y = cy - half_y; *to_y = cy + half_y; *from_x = *to_x = cx; return true;
		default: return false;
	}
}

bool IsValidProfileName(const std::string &name)
{
	if(name.empty() || name.size() > 24)
		return false;
	for(char c : name)
	{
		if(!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_'))
			return false;
	}
	return true;
}

std::vector<std::string> AllHotkeyActions()
{
	return std::vector<std::string>(std::begin(HOTKEY_ACTIONS), std::end(HOTKEY_ACTIONS));
}

std::string NormaliseInputName(const std::string &name)
{
	// lower case, underscores kept (mouse_left), runs of spaces collapsed
	std::string n;
	bool space = false;
	for(char c : Lower(Trim(name)))
	{
		if(std::isspace(static_cast<unsigned char>(c)))
		{
			space = true;
			continue;
		}
		if(space && !n.empty())
			n += ' ';
		space = false;
		n += c;
	}
	for(const Alias &alias : INPUT_ALIASES)
	{
		if(n == alias.from)
			return alias.to;
	}
	return n;
}

bool IsMouseInputName(const std::string &name)
{
	for(const char *n : MOUSE_INPUT_NAMES)
	{
		if(name == n)
			return true;
	}
	return false;
}

// --------------------------------------------------------------------------
// Settings file reader: the part of TOML that ps5_kbm_settings.toml uses.
// [section] headers, key = value lines, # comments, strings, numbers, true/false
// and lists of those.
// --------------------------------------------------------------------------
namespace
{

struct Value
{
	enum Kind { String, Number, Bool, Array };
	Kind kind = String;
	std::string str;
	double num = 0.0;
	bool boolean = false;
	std::vector<Value> items;
	int line = 0;
};

struct Entry
{
	std::string key;
	Value value;
};

typedef std::map<std::string, std::vector<Entry>> Document;

std::string LineError(int line, const std::string &message)
{
	std::ostringstream out;
	out << "line " << line << ": " << message;
	return out.str();
}

/// Cuts a # comment off, leaving # inside quotes alone.
std::string StripComment(const std::string &line)
{
	char quote = 0;
	for(size_t i = 0; i < line.size(); i++)
	{
		const char c = line[i];
		if(quote)
		{
			if(c == '\\' && quote == '"')
				i++;
			else if(c == quote)
				quote = 0;
		}
		else if(c == '"' || c == '\'')
			quote = c;
		else if(c == '#')
			return line.substr(0, i);
	}
	return line;
}

/// Net count of [ minus ] outside quotes.
int BracketBalance(const std::string &text)
{
	int depth = 0;
	char quote = 0;
	for(size_t i = 0; i < text.size(); i++)
	{
		const char c = text[i];
		if(quote)
		{
			if(c == '\\' && quote == '"')
				i++;
			else if(c == quote)
				quote = 0;
		}
		else if(c == '"' || c == '\'')
			quote = c;
		else if(c == '[')
			depth++;
		else if(c == ']')
			depth--;
	}
	return depth;
}

void SkipSpace(const std::string &s, size_t *pos)
{
	while(*pos < s.size() && std::isspace(static_cast<unsigned char>(s[*pos])))
		(*pos)++;
}

bool ParseQuoted(const std::string &s, size_t *pos, std::string *out, std::string *error)
{
	const char quote = s[*pos];
	(*pos)++;
	out->clear();
	while(*pos < s.size())
	{
		char c = s[*pos];
		(*pos)++;
		if(c == quote)
			return true;
		if(c == '\\' && quote == '"')
		{
			if(*pos >= s.size())
				break;
			c = s[*pos];
			(*pos)++;
			switch(c)
			{
				case 'n': *out += '\n'; break;
				case 't': *out += '\t'; break;
				case '"': *out += '"'; break;
				case '\\': *out += '\\'; break;
				default:
					*error = std::string("\\") + c + " is not supported inside quotes";
					return false;
			}
			continue;
		}
		*out += c;
	}
	*error = "a quote is not closed";
	return false;
}

bool ParseValue(const std::string &s, size_t *pos, int line, Value *out, std::string *error)
{
	SkipSpace(s, pos);
	out->line = line;
	if(*pos >= s.size())
	{
		*error = "a value is missing after =";
		return false;
	}
	const char c = s[*pos];
	if(c == '"' || c == '\'')
	{
		out->kind = Value::String;
		return ParseQuoted(s, pos, &out->str, error);
	}
	if(c == '[')
	{
		out->kind = Value::Array;
		(*pos)++;
		for(;;)
		{
			SkipSpace(s, pos);
			if(*pos >= s.size())
			{
				*error = "a list is missing its closing ]";
				return false;
			}
			if(s[*pos] == ']')
			{
				(*pos)++;
				return true;
			}
			Value item;
			if(!ParseValue(s, pos, line, &item, error))
				return false;
			out->items.push_back(item);
			SkipSpace(s, pos);
			if(*pos < s.size() && s[*pos] == ',')
				(*pos)++;
			else if(*pos < s.size() && s[*pos] != ']')
			{
				*error = "list items must be separated by commas";
				return false;
			}
		}
	}
	// bare word: true, false or a number
	size_t end = *pos;
	while(end < s.size() && !std::isspace(static_cast<unsigned char>(s[end])) && s[end] != ',' && s[end] != ']')
		end++;
	std::string word = s.substr(*pos, end - *pos);
	*pos = end;
	if(word == "true" || word == "false")
	{
		out->kind = Value::Bool;
		out->boolean = word == "true";
		return true;
	}
	std::string digits;
	for(char w : word)
	{
		if(w != '_')
			digits += w;
	}
	char *parse_end = nullptr;
	const double num = digits.empty() ? 0.0 : std::strtod(digits.c_str(), &parse_end);
	if(digits.empty() || !parse_end || *parse_end != '\0' || !std::isfinite(num))
	{
		*error = "\"" + word + "\" is not a number, true or false. Text needs quotes.";
		return false;
	}
	out->kind = Value::Number;
	out->num = num;
	return true;
}

/// Cuts text into lines. Windows (CR LF), Unix (LF) and old Mac (CR) line ends all count,
/// so the reader and the saver always agree on where a line stops.
std::vector<std::string> SplitLines(const std::string &text, bool *uses_crlf = nullptr)
{
	std::vector<std::string> lines;
	std::string current;
	size_t crlf = 0, other = 0;
	for(size_t i = 0; i < text.size(); i++)
	{
		const char c = text[i];
		if(c == '\r' || c == '\n')
		{
			if(c == '\r' && i + 1 < text.size() && text[i + 1] == '\n')
			{
				i++;
				crlf++;
			}
			else
				other++;
			lines.push_back(current);
			current.clear();
		}
		else
			current += c;
	}
	if(!current.empty())
		lines.push_back(current);
	if(uses_crlf)
		*uses_crlf = crlf > other;
	return lines;
}

bool ParseDocument(const std::string &text, Document *doc, std::string *error)
{
	std::vector<std::string> lines = SplitLines(text);
	if(!lines.empty() && lines[0].compare(0, 3, "\xEF\xBB\xBF") == 0)
		lines[0].erase(0, 3); // byte order mark that Notepad may add

	std::string section;
	for(size_t i = 0; i < lines.size(); i++)
	{
		const int line_no = static_cast<int>(i) + 1;
		std::string line = Trim(StripComment(lines[i]));
		if(line.empty())
			continue;
		if(line[0] == '[')
		{
			if(line.size() < 3 || line[line.size() - 1] != ']' || line[1] == '[')
			{
				*error = LineError(line_no, "a section header must look like [name]");
				return false;
			}
			section = Lower(Trim(line.substr(1, line.size() - 2)));
			(*doc)[section]; // remember that the section exists even when it is empty
			continue;
		}

		// key
		size_t pos = 0;
		std::string key;
		if(line[0] == '"' || line[0] == '\'')
		{
			std::string quote_error;
			if(!ParseQuoted(line, &pos, &key, &quote_error))
			{
				*error = LineError(line_no, quote_error);
				return false;
			}
		}
		else
		{
			while(pos < line.size() && line[pos] != '=' && !std::isspace(static_cast<unsigned char>(line[pos])))
				pos++;
			key = line.substr(0, pos);
		}
		SkipSpace(line, &pos);
		if(key.empty() || pos >= line.size() || line[pos] != '=')
		{
			*error = LineError(line_no, "expected  name = value  (a key name with a space needs quotes, like \"left shift\" = \"cross\")");
			return false;
		}
		pos++;

		// value, which may be a list that continues on the following lines
		std::string value_text = line.substr(pos);
		while(BracketBalance(value_text) > 0 && i + 1 < lines.size())
		{
			i++;
			value_text += " " + Trim(StripComment(lines[i]));
		}
		Entry entry;
		entry.key = key;
		size_t value_pos = 0;
		std::string value_error;
		if(!ParseValue(value_text, &value_pos, line_no, &entry.value, &value_error))
		{
			*error = LineError(line_no, value_error);
			return false;
		}
		SkipSpace(value_text, &value_pos);
		if(value_pos < value_text.size())
		{
			*error = LineError(line_no, "unexpected text after the value: " + value_text.substr(value_pos));
			return false;
		}
		if(section.empty())
		{
			*error = LineError(line_no, "\"" + key + "\" must be under a [section] header");
			return false;
		}
		(*doc)[section].push_back(entry);
	}
	return true;
}

const Value *Find(const Document &doc, const std::string &section, const std::string &key)
{
	auto it = doc.find(section);
	if(it == doc.end())
		return nullptr;
	const Value *found = nullptr;
	for(const Entry &entry : it->second)
	{
		if(Lower(entry.key) == key)
			found = &entry.value; // the last one wins
	}
	return found;
}

bool ReadNumber(const Document &doc, const std::string &section, const char *key, double *dst, std::string *error)
{
	const Value *v = Find(doc, section, key);
	if(!v)
		return true;
	if(v->kind != Value::Number)
	{
		*error = LineError(v->line, "[" + section + "] " + key + " must be a number");
		return false;
	}
	*dst = v->num;
	return true;
}

bool ReadBool(const Document &doc, const std::string &section, const char *key, bool *dst, std::string *error)
{
	const Value *v = Find(doc, section, key);
	if(!v)
		return true;
	if(v->kind != Value::Bool)
	{
		*error = LineError(v->line, "[" + section + "] " + key + " must be true or false");
		return false;
	}
	*dst = v->boolean;
	return true;
}

/// A string, or a list of strings.
bool ReadNames(const Value &v, std::vector<std::string> *out)
{
	out->clear();
	if(v.kind == Value::String)
	{
		if(!Trim(v.str).empty())
			out->push_back(v.str);
		return true;
	}
	if(v.kind != Value::Array)
		return false;
	for(const Value &item : v.items)
	{
		if(item.kind != Value::String)
			return false;
		if(!Trim(item.str).empty())
			out->push_back(item.str);
	}
	return true;
}

// The values a key set may change: [mouse], [movement], [triggers], [wheel], [touchpad],
// or the same sections with ".name" behind them.
bool ApplyValueSections(const Document &doc, const std::string &suffix, Settings *s, std::string *error)
{
	return ReadNumber(doc, "mouse" + suffix, "full_speed", &s->mouse.full_speed, error)
		&& ReadNumber(doc, "mouse" + suffix, "exponent", &s->mouse.exponent, error)
		&& ReadNumber(doc, "mouse" + suffix, "anti_deadzone", &s->mouse.anti_deadzone, error)
		&& ReadNumber(doc, "mouse" + suffix, "smoothing_ms", &s->mouse.smoothing_ms, error)
		&& ReadNumber(doc, "mouse" + suffix, "stop_ms", &s->mouse.stop_ms, error)
		&& ReadNumber(doc, "mouse" + suffix, "y_scale", &s->mouse.y_scale, error)
		&& ReadBool(doc, "mouse" + suffix, "invert_y", &s->mouse.invert_y, error)
		&& ReadNumber(doc, "mouse" + suffix, "noise_floor", &s->mouse.noise_floor, error)
		&& ReadBool(doc, "mouse" + suffix, "raw", &s->mouse.raw, error)
		&& ReadNumber(doc, "movement" + suffix, "walk_scale", &s->walk_scale, error)
		&& ReadNumber(doc, "triggers" + suffix, "soft_scale", &s->soft_scale, error)
		&& ReadNumber(doc, "triggers" + suffix, "ramp_ms", &s->ramp_ms, error)
		&& ReadNumber(doc, "wheel" + suffix, "pulse_ms", &s->pulse_ms, error)
		&& ReadNumber(doc, "touchpad" + suffix, "swipe_ms", &s->swipe_ms, error);
}

// A [bindings] or [bindings.name] section: it replaces the keys completely.
bool ApplyBindings(const std::string &section, const std::vector<Entry> &entries, Settings *s, std::string *error)
{
	s->bindings.clear();
	for(const Entry &entry : entries)
	{
		const std::string input = NormaliseInputName(entry.key);
		std::vector<std::string> names;
		if(input.empty() || !ReadNames(entry.value, &names))
		{
			*error = LineError(entry.value.line, "[" + section + "] " + entry.key + " must be a target in quotes, or a list of them");
			return false;
		}
		std::vector<Target> targets;
		for(const std::string &name : names)
		{
			Target target;
			if(!TargetFromName(name, &target))
			{
				*error = LineError(entry.value.line, "\"" + name + "\" is not a target. Targets: " + AllTargetNames());
				return false;
			}
			if(std::find(targets.begin(), targets.end(), target) == targets.end())
				targets.push_back(target);
		}
		if(targets.empty())
			s->bindings.erase(input);
		else
			s->bindings[input] = targets;
	}
	return true;
}

bool ApplyDocument(const Document &doc, Settings *s, std::string *error, const std::string *use_profile = nullptr)
{
	double tick_hz = s->tick_hz;
	if(!ReadBool(doc, "general", "enabled", &s->enabled, error)
		|| !ReadNumber(doc, "general", "tick_hz", &tick_hz, error)
		|| !ReadBool(doc, "general", "click_to_capture", &s->click_to_capture, error)
		|| !ReadBool(doc, "general", "show_messages", &s->show_messages, error)
		|| !ReadNumber(doc, "general", "min_press_ms", &s->min_press_ms, error)
		|| !ReadBool(doc, "general", "block_system_keys", &s->block_system_keys, error)
		|| !ReadBool(doc, "general", "console_typing", &s->console_typing, error)
		|| !ReadBool(doc, "general", "touchpad_with_keys", &s->touchpad_with_keys, error)
		|| !ApplyValueSections(doc, std::string(), s, error))
		return false;

	// the named key sets in the file, and the one in use
	s->profiles.clear();
	for(const auto &section : doc)
	{
		const size_t dot = section.first.find('.');
		if(dot == std::string::npos)
			continue;
		const std::string base = section.first.substr(0, dot);
		const std::string name = section.first.substr(dot + 1);
		bool known = false;
		for(const char *profile_section : PROFILE_SECTIONS)
			known = known || base == profile_section;
		if(!known)
			continue;
		if(!IsValidProfileName(name))
		{
			s->warnings.push_back("[" + section.first + "]: a key set name may only have lower-case letters, digits, - and _; this section is ignored");
			continue;
		}
		if(std::find(s->profiles.begin(), s->profiles.end(), name) == s->profiles.end())
			s->profiles.push_back(name);
	}
	std::sort(s->profiles.begin(), s->profiles.end());
	std::string profile;
	if(use_profile)
		profile = Lower(Trim(*use_profile));
	else if(const Value *v = Find(doc, "general", "profile"))
	{
		if(v->kind != Value::String)
		{
			*error = LineError(v->line, "[general] profile must be a name in quotes, or \"\" for the default keys");
			return false;
		}
		profile = Lower(Trim(v->str));
	}
	if(profile == "default")
		profile.clear();
	if(!profile.empty() && std::find(s->profiles.begin(), s->profiles.end(), profile) == s->profiles.end())
	{
		s->warnings.push_back("the key set \"" + profile + "\" is not in the settings file; the default keys are used");
		profile.clear();
	}
	s->profile = profile;
	if(!profile.empty() && !ApplyValueSections(doc, "." + profile, s, error))
		return false;

	s->tick_hz = static_cast<int>(Clamp(std::round(tick_hz), 30.0, 1000.0));
	s->walk_scale = Clamp(s->walk_scale, 0.0, 1.0);
	s->pulse_ms = std::max(10.0, s->pulse_ms);
	s->min_press_ms = Clamp(s->min_press_ms, 0.0, 500.0);
	s->soft_scale = Clamp(s->soft_scale, 0.0, 1.0);
	s->ramp_ms = Clamp(s->ramp_ms, 0.0, 2000.0);
	s->swipe_ms = Clamp(s->swipe_ms, 40.0, 1000.0);

	// [hotkeys]: listed actions replace their default, the others keep it
	auto hotkeys = doc.find("hotkeys");
	if(hotkeys != doc.end())
	{
		for(const Entry &entry : hotkeys->second)
		{
			std::string action = Lower(Trim(entry.key));
			if(action == "print_settings") // name used by early ps5_kbm versions
				action = "save_settings";
			if(action == "quit")
				continue; // the standalone script's quit key has no meaning inside chiaki-ng
			bool known = false;
			for(const char *a : HOTKEY_ACTIONS)
				known = known || action == a;
			if(!known)
			{
				s->warnings.push_back(LineError(entry.value.line, "[hotkeys] \"" + entry.key + "\" is not an action and is ignored"));
				continue;
			}
			std::vector<std::string> names;
			if(!ReadNames(entry.value, &names))
			{
				*error = LineError(entry.value.line, "[hotkeys] " + entry.key + " must be a key name in quotes, or a list of them");
				return false;
			}
			for(std::string &name : names)
				name = NormaliseInputName(name);
			s->hotkeys[action] = names;
		}
	}

	// [bindings]: when the section is present it replaces the default keys completely, and
	// the key set in use replaces them again with its own list
	auto bindings = doc.find("bindings");
	if(bindings != doc.end() && !ApplyBindings("bindings", bindings->second, s, error))
		return false;
	if(!s->profile.empty())
	{
		auto own = doc.find("bindings." + s->profile);
		if(own != doc.end() && !ApplyBindings(own->first, own->second, s, error))
			return false;
	}

	// The key sets that are not in use are read as well, so that a mistake in one of them is
	// reported now, with its line number, and not when it is switched to in the middle of a game.
	for(const std::string &name : s->profiles)
	{
		if(name == s->profile)
			continue;
		Settings other = *s;
		if(!ApplyValueSections(doc, "." + name, &other, error))
			return false;
		auto own = doc.find("bindings." + name);
		if(own != doc.end() && !ApplyBindings(own->first, own->second, &other, error))
			return false;
	}

	for(const auto &hotkey : s->hotkeys)
	{
		for(const std::string &name : hotkey.second)
		{
			if(s->bindings.count(name))
				s->warnings.push_back("\"" + name + "\" is both a key binding and the " + hotkey.first + " hotkey; the hotkey wins");
		}
	}
	return true;
}

} // namespace

namespace
{
bool g_mac_defaults = false;
std::string g_mac_text;
} // namespace

void UseMacDefaults(bool on)
{
	g_mac_defaults = on;
}

const char *DefaultSettingsText()
{
	if(!g_mac_defaults)
		return DEFAULT_SETTINGS_TEXT;
	if(g_mac_text.empty())
	{
		g_mac_text = DEFAULT_SETTINGS_TEXT;
		const std::string from = "\"left ctrl\" = \"l3\"\n";
		const std::string to = "\"left alt\" = \"l3\"           # the Option key: Control with the arrow keys belongs to Mission Control\n";
		const size_t at = g_mac_text.find(from);
		if(at != std::string::npos)
			g_mac_text.replace(at, from.size(), to);
	}
	return g_mac_text.c_str();
}

Settings DefaultSettings()
{
	Settings s;
	Document doc;
	std::string error;
	// The defaults are read from the same text that is written to the settings file,
	// so the file and the built-in values cannot drift apart.
	if(ParseDocument(DefaultSettingsText(), &doc, &error))
		ApplyDocument(doc, &s, &error);
	s.warnings.clear();
	return s;
}

bool ParseSettings(const std::string &text, Settings *out, std::string *error, const std::string *use_profile)
{
	std::string local_error;
	if(!error)
		error = &local_error;
	Settings s = DefaultSettings();
	Document doc;
	if(!ParseDocument(text, &doc, error) || !ApplyDocument(doc, &s, error, use_profile))
	{
		*out = DefaultSettings();
		return false;
	}
	*out = s;
	return true;
}

namespace
{

struct TextItem
{
	std::string key;
	std::string value;
	bool done;
};

// Replaces the values of the given keys under [wanted], keeping every other line and
// comment as it is. Keys that are not there yet are added under the header, and the
// section is added at the end when it is missing.
std::string ReplaceValuesInText(const std::string &text, const std::string &wanted, std::vector<TextItem> items)
{
	bool uses_crlf = false;
	std::vector<std::string> lines = SplitLines(text, &uses_crlf);
	const std::string bom = !lines.empty() && lines[0].compare(0, 3, "\xEF\xBB\xBF") == 0 ? "\xEF\xBB\xBF" : "";
	if(!bom.empty())
		lines[0].erase(0, 3);

	std::string section;
	int header = -1;
	for(size_t i = 0; i < lines.size(); i++)
	{
		const std::string bare = Trim(StripComment(lines[i]));
		if(bare.empty())
			continue;
		if(bare[0] == '[')
		{
			section = bare.size() >= 2 ? Lower(Trim(bare.substr(1, bare.size() - 2))) : std::string();
			if(section == wanted && header < 0)
				header = static_cast<int>(i);
			continue;
		}
		if(section != wanted)
			continue;
		// the key, read the way the reader reads it: it may stand in quotes
		const std::string &line = lines[i];
		size_t eq = 0;
		while(eq < line.size() && std::isspace(static_cast<unsigned char>(line[eq])))
			eq++;
		std::string key;
		if(eq < line.size() && (line[eq] == '"' || line[eq] == '\''))
		{
			std::string quote_error;
			if(!ParseQuoted(line, &eq, &key, &quote_error))
				continue;
		}
		else
		{
			const size_t key_begin = eq;
			while(eq < line.size() && line[eq] != '=' && !std::isspace(static_cast<unsigned char>(line[eq])))
				eq++;
			key = line.substr(key_begin, eq - key_begin);
		}
		while(eq < line.size() && std::isspace(static_cast<unsigned char>(line[eq])))
			eq++;
		if(eq >= line.size() || line[eq] != '=')
			continue;
		key = Lower(key);
		for(TextItem &item : items)
		{
			if(key != item.key)
				continue;
			// keep the spacing after = and anything from the comment on
			size_t value_begin = eq + 1;
			while(value_begin < lines[i].size() && std::isspace(static_cast<unsigned char>(lines[i][value_begin])))
				value_begin++;
			size_t value_end = value_begin;
			if(value_end < lines[i].size() && (lines[i][value_end] == '"' || lines[i][value_end] == '\''))
			{
				// text in quotes ends at its closing quote, whatever stands inside
				const char quote = lines[i][value_end];
				value_end++;
				while(value_end < lines[i].size() && lines[i][value_end] != quote)
					value_end += (lines[i][value_end] == '\\' && quote == '"' && value_end + 1 < lines[i].size()) ? 2 : 1;
				if(value_end < lines[i].size())
					value_end++;
			}
			else
			{
				while(value_end < lines[i].size() && !std::isspace(static_cast<unsigned char>(lines[i][value_end])) && lines[i][value_end] != '#')
					value_end++;
			}
			const size_t old_len = value_end - value_begin;
			std::string rest = lines[i].substr(value_end);
			const size_t new_len = item.value.size();
			// keep a trailing comment in its column when the number changes length
			if(new_len < old_len && !rest.empty())
				rest.insert(0, old_len - new_len, ' ');
			else if(new_len > old_len)
			{
				size_t spare = 0;
				while(spare < rest.size() && rest[spare] == ' ')
					spare++;
				const size_t remove = std::min(new_len - old_len, spare > 1 ? spare - 1 : 0);
				rest.erase(0, remove);
			}
			lines[i] = lines[i].substr(0, value_begin) + item.value + rest;
			item.done = true;
		}
	}

	// values that were not in the file yet
	std::vector<std::string> missing;
	for(const TextItem &item : items)
	{
		if(!item.done)
			missing.push_back(item.key + " = " + item.value);
	}
	if(!missing.empty())
	{
		if(header < 0)
		{
			lines.push_back("");
			lines.push_back("[" + wanted + "]");
			header = static_cast<int>(lines.size()) - 1;
		}
		lines.insert(lines.begin() + header + 1, missing.begin(), missing.end());
	}

	std::string out = bom;
	for(const std::string &line : lines)
		out += line + (uses_crlf ? "\r\n" : "\n");
	return out;
}

} // namespace

std::string UpdateAimInSettingsText(const std::string &text, const MouseSettings &mouse, const std::string &profile)
{
	char speed[64], curve[64];
	std::snprintf(speed, sizeof(speed), "%.0f", mouse.full_speed);
	std::snprintf(curve, sizeof(curve), "%.2f", mouse.exponent);
	const std::string section = IsValidProfileName(profile) ? "mouse." + profile : std::string("mouse");
	return ReplaceValuesInText(text, section, { { "full_speed", speed, false }, { "exponent", curve, false } });
}

std::string SetProfileInSettingsText(const std::string &text, const std::string &profile)
{
	const std::string name = IsValidProfileName(profile) ? profile : std::string();
	return ReplaceValuesInText(text, "general", { { "profile", "\"" + name + "\"", false } });
}

// --------------------------------------------------------------------------
// The whole file written out again, for the settings screen
// --------------------------------------------------------------------------
namespace
{

std::string Number(double value)
{
	char buf[64];
	std::snprintf(buf, sizeof(buf), "%.10g", value);
	return buf;
}

std::string Quoted(const std::string &text)
{
	std::string out = "\"";
	for(char c : text)
	{
		if(c == '\n')
			out += "\\n";
		else if(c == '\t')
			out += "\\t";
		else
		{
			if(c == '"' || c == '\\')
				out += '\\';
			out += c;
		}
	}
	return out + "\"";
}

// a key name may stand without quotes when it is one plain word
std::string KeyText(const std::string &name)
{
	bool plain = !name.empty();
	for(char c : name)
		plain = plain && ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-');
	return plain ? name : Quoted(name);
}

std::string NameList(const std::vector<std::string> &names)
{
	if(names.size() == 1)
		return Quoted(names[0]);
	std::string out = "[";
	for(size_t i = 0; i < names.size(); i++)
		out += (i ? ", " : "") + Quoted(names[i]);
	return out + "]";
}

void WriteValueSections(std::string *out, const std::string &suffix, const Settings &s)
{
	*out += "[mouse" + suffix + "]\n";
	*out += "full_speed = " + Number(s.mouse.full_speed) + "\n";
	*out += "exponent = " + Number(s.mouse.exponent) + "\n";
	*out += "anti_deadzone = " + Number(s.mouse.anti_deadzone) + "\n";
	*out += "smoothing_ms = " + Number(s.mouse.smoothing_ms) + "\n";
	*out += "stop_ms = " + Number(s.mouse.stop_ms) + "\n";
	*out += "y_scale = " + Number(s.mouse.y_scale) + "\n";
	*out += std::string("invert_y = ") + (s.mouse.invert_y ? "true" : "false") + "\n";
	*out += "noise_floor = " + Number(s.mouse.noise_floor) + "\n";
	*out += std::string("raw = ") + (s.mouse.raw ? "true" : "false") + "\n\n";
	*out += "[movement" + suffix + "]\nwalk_scale = " + Number(s.walk_scale) + "\n\n";
	*out += "[triggers" + suffix + "]\nsoft_scale = " + Number(s.soft_scale) + "\nramp_ms = " + Number(s.ramp_ms) + "\n\n";
	*out += "[wheel" + suffix + "]\npulse_ms = " + Number(s.pulse_ms) + "\n\n";
	*out += "[touchpad" + suffix + "]\nswipe_ms = " + Number(s.swipe_ms) + "\n\n";
}

void WriteBindings(std::string *out, const std::string &suffix, const Settings &s)
{
	*out += "[bindings" + suffix + "]\n";
	for(const auto &binding : s.bindings)
	{
		std::vector<std::string> names;
		for(Target target : binding.second)
			names.push_back(TargetName(target));
		if(!names.empty())
			*out += KeyText(binding.first) + " = " + NameList(names) + "\n";
	}
	*out += "\n";
}

} // namespace

const char *const SETTINGS_SCREEN_MARK = "# Written by the settings screen (F2).";

std::string WriteSettingsText(const std::vector<NamedSettings> &sets, const std::string &active)
{
	if(sets.empty())
		return DefaultSettingsText();
	const Settings &base = sets[0].settings;
	std::string out;
	out += "# Keyboard and mouse settings for chiaki-ng (built-in ps5_kbm).\n";
	out += std::string(SETTINGS_SCREEN_MARK) + " It can still be changed with a text editor.\n";
	out += "# Delete this file to get the defaults back, with a comment on every setting.\n\n";
	out += "[general]\n";
	out += std::string("enabled = ") + (base.enabled ? "true" : "false") + "\n";
	out += "tick_hz = " + Number(base.tick_hz) + "\n";
	out += std::string("click_to_capture = ") + (base.click_to_capture ? "true" : "false") + "\n";
	out += std::string("show_messages = ") + (base.show_messages ? "true" : "false") + "\n";
	out += "min_press_ms = " + Number(base.min_press_ms) + "\n";
	out += std::string("block_system_keys = ") + (base.block_system_keys ? "true" : "false") + "\n";
	out += std::string("console_typing = ") + (base.console_typing ? "true" : "false") + "\n";
	out += std::string("touchpad_with_keys = ") + (base.touchpad_with_keys ? "true" : "false") + "\n";
	bool active_exists = false;
	for(size_t i = 1; i < sets.size(); i++)
		active_exists = active_exists || sets[i].name == active;
	out += "profile = " + Quoted(active_exists ? active : std::string()) + "    # the key set in use; \"\" is the default set\n\n";

	WriteValueSections(&out, std::string(), base);

	out += "[hotkeys]\n";
	for(const char *action : HOTKEY_ACTIONS)
	{
		auto it = base.hotkeys.find(action);
		out += std::string(action) + " = " + NameList(it == base.hotkeys.end() ? std::vector<std::string>() : it->second) + "\n";
	}
	out += "\n# Left side: a key or mouse_left mouse_middle mouse_right mouse_x1 mouse_x2 wheel_up wheel_down.\n";
	out += "# Right side: one target, or a list. Targets: " + AllTargetNames() + "\n";
	WriteBindings(&out, std::string(), base);

	for(size_t i = 1; i < sets.size(); i++)
	{
		if(!IsValidProfileName(sets[i].name))
			continue;
		out += "# ---- key set \"" + sets[i].name + "\" ----\n";
		WriteValueSections(&out, "." + sets[i].name, sets[i].settings);
		WriteBindings(&out, "." + sets[i].name, sets[i].settings);
	}
	return out;
}

// --------------------------------------------------------------------------
// Mouse movement -> right stick
// --------------------------------------------------------------------------
MouseAim::MouseAim(const MouseSettings &settings) : s(settings)
{
	s.full_speed = std::max(1.0, s.full_speed);
	s.exponent = Clamp(s.exponent, 0.05, 4.0);
	s.anti_deadzone = Clamp(s.anti_deadzone, 0.0, 0.95);
	s.smoothing_ms = std::max(0.0, s.smoothing_ms);
	s.stop_ms = std::max(0.0, s.stop_ms);
	s.noise_floor = std::max(0.0, s.noise_floor);
}

void MouseAim::Feed(double dx, double dy)
{
	acc_x += dx;
	acc_y += dy;
}

void MouseAim::Reset()
{
	acc_x = acc_y = vx = vy = idle_s = 0.0;
}

std::pair<double, double> MouseAim::Update(double dt_s)
{
	const double dt = Clamp(dt_s, 1e-4, 0.05);
	const bool moved = acc_x != 0.0 || acc_y != 0.0;
	const double raw_vx = acc_x / dt;
	const double raw_vy = acc_y / dt;
	acc_x = acc_y = 0.0;

	if(moved)
		idle_s = 0.0;
	else
	{
		// One late step does not mean the mouse stopped: when the program was held up (a slow
		// frame, a busy machine), the movement of that time is still waiting to be read, and
		// timers are served before input. So a single step counts for at most half the stop
		// time: it takes two steps in a row with nothing in them to centre the stick.
		idle_s += std::min(dt, s.stop_ms / 2000.0);
		if(idle_s >= s.stop_ms / 1000.0)
		{
			vx = vy = 0.0;
			return { 0.0, 0.0 };
		}
	}

	const double tau = s.smoothing_ms / 1000.0;
	const double alpha = tau <= 0.0 ? 1.0 : 1.0 - std::exp(-dt / tau);
	vx += alpha * (raw_vx - vx);
	vy += alpha * (raw_vy - vy);

	const double out_vx = vx;
	const double out_vy = vy * s.y_scale;
	const double speed = std::hypot(out_vx, out_vy);
	if(speed <= 0.0 || speed < s.noise_floor)
		return { 0.0, 0.0 };
	const double mag = std::pow(std::min(1.0, speed / s.full_speed), s.exponent);
	const double out = s.anti_deadzone + (1.0 - s.anti_deadzone) * mag;
	double rx = out * out_vx / speed;
	double ry = -out * out_vy / speed; // mouse y grows downward, stick y grows upward
	if(s.invert_y)
		ry = -ry;
	return { rx, ry };
}

void MouseAim::SpeedUp()
{
	s.full_speed = std::max(200.0, s.full_speed * 0.9);
}

void MouseAim::SpeedDown()
{
	s.full_speed = std::min(40000.0, s.full_speed / 0.9);
}

void MouseAim::CurveUp()
{
	s.exponent = std::min(2.0, std::round((s.exponent + 0.05) * 100.0) / 100.0);
}

void MouseAim::CurveDown()
{
	s.exponent = std::max(0.2, std::round((s.exponent - 0.05) * 100.0) / 100.0);
}

// --------------------------------------------------------------------------
// Held keys / buttons -> PadState
// --------------------------------------------------------------------------
Mapper::Mapper(const Settings &settings)
	: bindings(settings.bindings),
	aim(settings.mouse),
	walk_scale(Clamp(settings.walk_scale, 0.0, 1.0)),
	pulse_s(std::max(0.01, settings.pulse_ms / 1000.0)),
	min_press_s(Clamp(settings.min_press_ms, 0.0, 500.0) / 1000.0),
	soft_scale(Clamp(settings.soft_scale, 0.0, 1.0)),
	ramp_s(Clamp(settings.ramp_ms, 0.0, 2000.0) / 1000.0),
	swipe_s(Clamp(settings.swipe_ms, 40.0, 1000.0) / 1000.0)
{
}

bool Mapper::IsBound(const std::string &name) const
{
	return bindings.count(name) != 0;
}

const std::vector<Target> *Mapper::TargetsFor(const std::string &name) const
{
	auto it = bindings.find(name);
	return it == bindings.end() ? nullptr : &it->second;
}

void Mapper::InputDown(const std::string &name)
{
	if(!bindings.count(name))
		return;
	if(held.insert(name).second)
	{
		unseen.insert(name); // its time is taken at the next Tick, the first state it is part of
		QueueSwipes(bindings[name]);
	}
}

void Mapper::QueueSwipes(const std::vector<Target> &targets)
{
	for(Target target : targets)
	{
		int unused;
		// a few may wait their turn; more than that would only play out long after the keys
		if(SwipePath(target, &unused, &unused, &unused, &unused) && swipes_waiting.size() < 4)
			swipes_waiting.push_back(target);
	}
}

void Mapper::InputUp(const std::string &name)
{
	if(!held.erase(name))
		return;
	// A press shorter than min_press_ms stays down until it has been sent for that long.
	// Without this a tap that starts and ends between two Ticks would never be sent at all
	// (a macro key, a tap from another program), and one a little longer could be over
	// before a game that reads the controller once per frame has looked.
	const std::vector<Target> &targets = bindings[name];
	if(unseen.erase(name))
	{
		// no Tick has seen it yet: the next one starts the press
		tapped.insert(tapped.end(), targets.begin(), targets.end());
	}
	else
	{
		const double until = down_at[name] + min_press_s;
		if(until > last_now_s)
		{
			for(Target target : targets)
				pulses.push_back({ target, until });
		}
	}
	down_at.erase(name);
}

void Mapper::Pulse(const std::string &name, double now_s)
{
	auto it = bindings.find(name);
	if(it == bindings.end())
		return;
	for(Target target : it->second)
		pulses.push_back({ target, now_s + pulse_s });
	QueueSwipes(it->second);
}

void Mapper::ReleaseAll()
{
	held.clear();
	unseen.clear();
	down_at.clear();
	tapped.clear();
	pulses.clear();
	swipes_waiting.clear();
	swiping = false;
	l2_level = r2_level = 0.0;
	aim.Reset();
	last_aim = { 0.0, 0.0 };
	aim_wait_s = 0.0;
	last_sticks[0] = last_sticks[1] = last_sticks[2] = last_sticks[3] = 0.0;
}

PadState Mapper::Tick(double dt_s, double now_s, bool with_aim)
{
	bool active[static_cast<size_t>(Target::Count)] = {};
	for(const std::string &name : held)
	{
		for(Target target : bindings[name])
			active[static_cast<size_t>(target)] = true;
	}
	last_now_s = now_s;
	for(const std::string &name : unseen)
		down_at[name] = now_s;
	unseen.clear();
	pulses.erase(std::remove_if(pulses.begin(), pulses.end(),
			[now_s](const std::pair<Target, double> &p) { return p.second <= now_s; }),
		pulses.end());
	for(Target target : tapped)
	{
		// pressed and released since the last Tick: part of this state in any case, and of
		// the following ones for min_press_ms
		active[static_cast<size_t>(target)] = true;
		if(min_press_s > 0.0)
			pulses.push_back({ target, now_s + min_press_s });
	}
	tapped.clear();
	for(const auto &pulse : pulses)
		active[static_cast<size_t>(pulse.first)] = true;
	auto on = [&active](Target t) { return active[static_cast<size_t>(t)] ? 1.0 : 0.0; };

	double lx = on(Target::LsRight) - on(Target::LsLeft);
	double ly = on(Target::LsUp) - on(Target::LsDown);
	ClampUnit(&lx, &ly);
	if(active[static_cast<size_t>(Target::Walk)])
	{
		lx *= walk_scale;
		ly *= walk_scale;
	}

	std::pair<double, double> aim_out = last_aim;
	if(with_aim)
	{
		// mouse speed is distance / time: the time is all of it since the last full step
		aim_out = last_aim = aim.Update(dt_s + aim_wait_s);
		aim_wait_s = 0.0;
	}
	else
		aim_wait_s += std::max(0.0, dt_s);
	double rx = aim_out.first + on(Target::RsRight) - on(Target::RsLeft);
	double ry = aim_out.second + on(Target::RsUp) - on(Target::RsDown);
	ClampUnit(&rx, &ry);

	last_sticks[0] = lx;
	last_sticks[1] = ly;
	last_sticks[2] = rx;
	last_sticks[3] = ry;

	PadState state;
	for(size_t i = 0; i < static_cast<size_t>(Target::Count); i++)
	{
		if(active[i])
			state.buttons |= TargetButtonBit(static_cast<Target>(i));
	}
	// Triggers: fully pressed, or part of the way while the "soft" key is held. With ramp_ms
	// they take that long to travel from released to full; letting go is at once.
	const double full = active[static_cast<size_t>(Target::Soft)] ? soft_scale : 1.0;
	struct { Target target; double *level; uint8_t *out; } triggers[] = {
		{ Target::L2, &l2_level, &state.l2 }, { Target::R2, &r2_level, &state.r2 },
	};
	for(const auto &trigger : triggers)
	{
		const double goal = active[static_cast<size_t>(trigger.target)] ? full : 0.0;
		if(ramp_s > 0.0 && goal > *trigger.level)
			*trigger.level = std::min(goal, *trigger.level + std::max(0.0, dt_s) / ramp_s);
		else
			*trigger.level = goal;
		*trigger.out = static_cast<uint8_t>(std::lround(*trigger.level * 255.0));
	}

	// Touchpad swipes: one at a time. The finger goes down at the first point, travels to
	// the last one in swipe_ms and lifts. The state of the Tick in which it lifts has no
	// finger in it, so the console always sees the finger up between two swipes.
	if(swiping && now_s - swipe_began_s >= swipe_s)
		swiping = false;
	else if(!swiping && !swipes_waiting.empty())
	{
		swiping = true;
		swipe = swipes_waiting.front();
		swipes_waiting.erase(swipes_waiting.begin());
		swipe_began_s = now_s;
		swipe_id = next_swipe_id;
		next_swipe_id = static_cast<uint8_t>((next_swipe_id + 1) % 100);
	}
	if(swiping)
	{
		int from_x = 0, from_y = 0, to_x = 0, to_y = 0;
		SwipePath(swipe, &from_x, &from_y, &to_x, &to_y);
		const double t = Clamp((now_s - swipe_began_s) / swipe_s, 0.0, 1.0);
		state.touch = true;
		state.touch_id = swipe_id;
		state.touch_x = static_cast<uint16_t>(std::lround(from_x + (to_x - from_x) * t));
		state.touch_y = static_cast<uint16_t>(std::lround(from_y + (to_y - from_y) * t));
	}
	state.left_x = Quantize(lx);
	state.left_y = Quantize(-ly);
	state.right_x = Quantize(rx);
	state.right_y = Quantize(-ry);
	return state;
}

PadState ExpectedStateFor(const std::vector<Target> &targets, const Settings &settings)
{
	const double walk_scale = settings.walk_scale;
	auto has = [&targets](Target t) { return std::find(targets.begin(), targets.end(), t) != targets.end(); };
	PadState state;
	struct { Target target; uint32_t bit; } buttons[] = {
		{ Target::Cross, PAD_CROSS }, { Target::Circle, PAD_CIRCLE }, { Target::Square, PAD_SQUARE },
		{ Target::Triangle, PAD_TRIANGLE }, { Target::L1, PAD_L1 }, { Target::R1, PAD_R1 },
		{ Target::L3, PAD_L3 }, { Target::R3, PAD_R3 }, { Target::Share, PAD_SHARE },
		{ Target::Options, PAD_OPTIONS }, { Target::PS, PAD_PS }, { Target::Touchpad, PAD_TOUCHPAD },
		{ Target::DpadUp, PAD_DPAD_UP }, { Target::DpadDown, PAD_DPAD_DOWN },
		{ Target::DpadLeft, PAD_DPAD_LEFT }, { Target::DpadRight, PAD_DPAD_RIGHT },
	};
	for(const auto &b : buttons)
	{
		if(has(b.target))
			state.buttons |= b.bit;
	}
	const uint8_t trigger = has(Target::Soft)
		? static_cast<uint8_t>(std::lround(Clamp(settings.soft_scale, 0.0, 1.0) * 255.0)) : 0xff;
	if(has(Target::L2))
		state.l2 = trigger;
	if(has(Target::R2))
		state.r2 = trigger;
	for(Target target : targets)
	{
		int from_x = 0, from_y = 0, to_x = 0, to_y = 0;
		if(SwipePath(target, &from_x, &from_y, &to_x, &to_y))
		{
			// the first swipe of a fresh mapper, at its first point
			state.touch = true;
			state.touch_id = 0;
			state.touch_x = static_cast<uint16_t>(from_x);
			state.touch_y = static_cast<uint16_t>(from_y);
			break;
		}
	}

	// sticks: a full push is 32767, opposite directions cancel, diagonals keep unit length
	const double scale = has(Target::Walk) ? Clamp(walk_scale, 0.0, 1.0) : 1.0;
	int lx = (has(Target::LsRight) ? 1 : 0) - (has(Target::LsLeft) ? 1 : 0);
	int ly = (has(Target::LsDown) ? 1 : 0) - (has(Target::LsUp) ? 1 : 0); // down = positive on the wire
	int rx = (has(Target::RsRight) ? 1 : 0) - (has(Target::RsLeft) ? 1 : 0);
	int ry = (has(Target::RsDown) ? 1 : 0) - (has(Target::RsUp) ? 1 : 0);
	const double left_len = (lx && ly) ? std::sqrt(0.5) : 1.0;
	const double right_len = (rx && ry) ? std::sqrt(0.5) : 1.0;
	state.left_x = static_cast<int16_t>(std::lround(lx * left_len * scale * 32767.0));
	state.left_y = static_cast<int16_t>(std::lround(ly * left_len * scale * 32767.0));
	state.right_x = static_cast<int16_t>(std::lround(rx * right_len * 32767.0));
	state.right_y = static_cast<int16_t>(std::lround(ry * right_len * 32767.0));
	return state;
}

std::string DescribePadState(const PadState &state)
{
	struct { uint32_t bit; const char *label; } labels[] = {
		{ PAD_CROSS, "Cross" }, { PAD_CIRCLE, "Circle" }, { PAD_SQUARE, "Square" }, { PAD_TRIANGLE, "Triangle" },
		{ PAD_L1, "L1" }, { PAD_R1, "R1" }, { PAD_L3, "L3" }, { PAD_R3, "R3" },
		{ PAD_SHARE, "Create" }, { PAD_OPTIONS, "Options" }, { PAD_PS, "PS" }, { PAD_TOUCHPAD, "Touchpad" },
		{ PAD_DPAD_UP, "D-pad up" }, { PAD_DPAD_DOWN, "D-pad down" },
		{ PAD_DPAD_LEFT, "D-pad left" }, { PAD_DPAD_RIGHT, "D-pad right" },
	};
	std::string out;
	auto add = [&out](const std::string &text) {
		if(!out.empty())
			out += ", ";
		out += text;
	};
	for(const auto &l : labels)
	{
		if(state.buttons & l.bit)
			add(l.label);
	}
	auto trigger = [&add](const char *name, uint8_t value) {
		if(value == 0xff)
			add(name);
		else if(value)
			add(std::string(name) + " " + std::to_string(static_cast<int>(std::lround(value / 2.55))) + "%");
	};
	trigger("L2", state.l2);
	trigger("R2", state.r2);
	if(state.touch)
		add("touchpad finger at " + std::to_string(state.touch_x) + ", " + std::to_string(state.touch_y));
	auto stick = [&add](const char *name, int16_t x, int16_t y) {
		if(!x && !y)
			return;
		char buf[64];
		// shown with up = positive, as percentages
		std::snprintf(buf, sizeof(buf), "%s %+d%% %+d%%", name,
			static_cast<int>(std::lround(x / 327.67)), static_cast<int>(std::lround(-y / 327.67)));
		add(buf);
	};
	stick("left stick", state.left_x, state.left_y);
	stick("right stick", state.right_x, state.right_y);
	return out.empty() ? "nothing pressed" : out;
}

uint32_t ActiveMask(const PadState &state)
{
	uint32_t mask = state.buttons & 0xffffu;
	if(state.l2)
		mask |= ACTIVE_L2;
	if(state.r2)
		mask |= ACTIVE_R2;
	if(state.left_x < 0)
		mask |= ACTIVE_LS_LEFT;
	if(state.left_x > 0)
		mask |= ACTIVE_LS_RIGHT;
	if(state.left_y < 0)
		mask |= ACTIVE_LS_UP;
	if(state.left_y > 0)
		mask |= ACTIVE_LS_DOWN;
	if(state.right_x < 0)
		mask |= ACTIVE_RS_LEFT;
	if(state.right_x > 0)
		mask |= ACTIVE_RS_RIGHT;
	if(state.right_y < 0)
		mask |= ACTIVE_RS_UP;
	if(state.right_y > 0)
		mask |= ACTIVE_RS_DOWN;
	if(state.touch)
		mask |= ACTIVE_TOUCH;
	return mask;
}

// --------------------------------------------------------------------------
// Latency of each press
// --------------------------------------------------------------------------
void LatencyMeter::Reset()
{
	waiting.clear();
	recent.clear();
	last_name.clear();
	last_ms = 0.0;
	count = 0;
}

void LatencyMeter::Pressed(const std::string &name, uint32_t should_be_active, double now_ms)
{
	// nothing to wait for: the input presses nothing by itself (walk, soft), or what it
	// presses is at the console already through another key
	if(!should_be_active || (console_active & should_be_active) == should_be_active)
		return;
	// the same key again while its first press is still on its way: the first one counts
	for(const Press &press : waiting)
	{
		if(press.name == name)
			return;
	}
	if(waiting.size() >= 64)
		waiting.erase(waiting.begin());
	waiting.push_back({ name, should_be_active, now_ms, false });
}

std::vector<std::string> LatencyMeter::Sent(uint32_t sent_active)
{
	std::vector<std::string> left_out;
	for(auto it = waiting.begin(); it != waiting.end();)
	{
		if((sent_active & it->mask) == it->mask)
		{
			it->sent = true;
			++it;
			continue;
		}
		// Not in what is being sent. A press that never was put nothing new on the controller.
		// One that was, and no longer is, has been taken back before it arrived (on a slow
		// test line). Either way, its control showing up later is not this press arriving.
		if(!it->sent)
			left_out.push_back(it->name);
		it = waiting.erase(it);
	}
	return left_out;
}

std::vector<LatencyMeter::Arrival> LatencyMeter::ConsoleHas(uint32_t active, double now_ms)
{
	console_active = active;
	std::vector<Arrival> arrived;
	for(auto it = waiting.begin(); it != waiting.end();)
	{
		if((active & it->mask) == it->mask)
		{
			Arrival arrival;
			arrival.name = it->name;
			arrival.ms = std::max(0.0, now_ms - it->at_ms);
			arrived.push_back(arrival);
			last_name = arrival.name;
			last_ms = arrival.ms;
			count++;
			recent.push_back(arrival.ms);
			if(recent.size() > KEPT)
				recent.erase(recent.begin());
			it = waiting.erase(it);
		}
		else if(now_ms - it->at_ms > 3000.0)
			it = waiting.erase(it); // it never showed at the console (cancelled out, or let go at once on a lossy line)
		else
			++it;
	}
	return arrived;
}

double LatencyMeter::Average() const
{
	if(recent.empty())
		return 0.0;
	double sum = 0.0;
	for(double ms : recent)
		sum += ms;
	return sum / static_cast<double>(recent.size());
}

double LatencyMeter::Slowest() const
{
	double slowest = 0.0;
	for(double ms : recent)
		slowest = std::max(slowest, ms);
	return slowest;
}

} // namespace kbm
