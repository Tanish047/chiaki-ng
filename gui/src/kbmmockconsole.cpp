// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// The console side of the mock wire. Deliberately free of chiaki-ng headers: everything
// this file knows about the packets is written down here, as a console would have it.
//
// Packet layout, as the console reads it
//
//   feedback state, 25 bytes (PS4) or 28 bytes (PS5)
//     0x00        0xa0
//     0x01..0x0c  motion: gyro x y z, accelerometer x y z (16 bit each, low byte first)
//     0x0d..0x10  orientation, packed
//     0x11..0x18  left x, left y, right x, right y (signed 16 bit, high byte first)
//     0x19..0x1b  PS5 only: 00 00 01
//
//   feedback history: the newest events first, each one of
//     80 CC VV            CC 80..8b: D-pad up, down, left, right, L1, R1, L2, R2, Cross,
//                         Circle, Square, Triangle. VV = 00 released, ff pressed; for L2 and
//                         R2 any value in between is how far the trigger is pulled
//     80 CC               CC 8c..91 released, ac..b1 pressed: Options, Create, PS, L3, R3,
//                         touchpad click
//     d0 ID XX XY YY      finger ID on the touchpad at x (12 bit), y (12 bit)
//     c0 ID XX XY YY      finger ID lifted
//
// Every event has a number, counting up. A history packet carries the number of its newest
// event and repeats a few older ones. The console remembers the last number it applied and
// takes only as many events from a packet as that number moved, so every event is applied
// once and a repeated packet changes nothing.

#include "kbmmockconsole.h"

#include <cstdio>

namespace kbm
{

namespace
{

struct ButtonName
{
	uint32_t button;
	const char *name;
};

const ButtonName BUTTON_NAMES[] = {
	{ CONSOLE_DPAD_UP, "D-pad up" }, { CONSOLE_DPAD_DOWN, "D-pad down" },
	{ CONSOLE_DPAD_LEFT, "D-pad left" }, { CONSOLE_DPAD_RIGHT, "D-pad right" },
	{ CONSOLE_L1, "L1" }, { CONSOLE_R1, "R1" },
	{ CONSOLE_CROSS, "Cross" }, { CONSOLE_CIRCLE, "Circle" },
	{ CONSOLE_SQUARE, "Square" }, { CONSOLE_TRIANGLE, "Triangle" },
	{ CONSOLE_OPTIONS, "Options" }, { CONSOLE_CREATE, "Create" }, { CONSOLE_PS, "PS" },
	{ CONSOLE_L3, "L3" }, { CONSOLE_R3, "R3" }, { CONSOLE_TOUCHPAD, "Touchpad" },
};

// events with a value byte: 80 CC VV
const uint32_t VALUE_BUTTONS[12] = {
	CONSOLE_DPAD_UP, CONSOLE_DPAD_DOWN, CONSOLE_DPAD_LEFT, CONSOLE_DPAD_RIGHT, // 80 81 82 83
	CONSOLE_L1, CONSOLE_R1,                                                    // 84 85
	0, 0,                                                                      // 86 87: L2 R2, analogue
	CONSOLE_CROSS, CONSOLE_CIRCLE, CONSOLE_SQUARE, CONSOLE_TRIANGLE,           // 88 89 8a 8b
};

// events without a value byte: 80 8c..91 released, 80 ac..b1 pressed
const uint32_t FLAG_BUTTONS[6] = {
	CONSOLE_OPTIONS, CONSOLE_CREATE, CONSOLE_PS, CONSOLE_L3, CONSOLE_R3, CONSOLE_TOUCHPAD,
};

struct Event
{
	enum Kind { Button, L2, R2, TouchDown, TouchUp } kind = Button;
	uint32_t button = 0;
	uint8_t value = 0;
	uint8_t touch_id = 0;
	uint16_t x = 0, y = 0;
};

int16_t ReadBigEndian16(const std::vector<uint8_t> &buf, size_t at)
{
	return static_cast<int16_t>(static_cast<uint16_t>((buf[at] << 8) | buf[at + 1]));
}

/// Reads one event at *pos. Returns false when the bytes are not an event.
bool ParseEvent(const std::vector<uint8_t> &buf, size_t *pos, Event *event, std::string *error)
{
	const size_t left = buf.size() - *pos;
	const uint8_t first = buf[*pos];
	if(first == 0x80)
	{
		if(left < 2)
		{
			*error = "a button event is cut short";
			return false;
		}
		const uint8_t code = buf[*pos + 1];
		if(code >= 0x80 && code <= 0x8b)
		{
			if(left < 3)
			{
				*error = "a button event is missing its value";
				return false;
			}
			const uint8_t value = buf[*pos + 2];
			*pos += 3;
			event->value = value;
			if(code == 0x86)
				event->kind = Event::L2;
			else if(code == 0x87)
				event->kind = Event::R2;
			else
			{
				event->kind = Event::Button;
				event->button = VALUE_BUTTONS[code - 0x80];
			}
			return true;
		}
		if((code >= 0x8c && code <= 0x91) || (code >= 0xac && code <= 0xb1))
		{
			const bool pressed = code >= 0xac;
			*pos += 2;
			event->kind = Event::Button;
			event->button = FLAG_BUTTONS[code - (pressed ? 0xac : 0x8c)];
			event->value = pressed ? 0xff : 0x00;
			return true;
		}
		char text[64];
		std::snprintf(text, sizeof(text), "unknown button code 0x%02x", code);
		*error = text;
		return false;
	}
	if(first == 0xd0 || first == 0xc0)
	{
		if(left < 5)
		{
			*error = "a touchpad event is cut short";
			return false;
		}
		event->kind = first == 0xd0 ? Event::TouchDown : Event::TouchUp;
		event->touch_id = buf[*pos + 1] & 0x7f;
		event->x = static_cast<uint16_t>((buf[*pos + 2] << 4) | (buf[*pos + 3] >> 4));
		event->y = static_cast<uint16_t>(((buf[*pos + 3] & 0x0f) << 8) | buf[*pos + 4]);
		*pos += 5;
		return true;
	}
	char text[64];
	std::snprintf(text, sizeof(text), "unknown event type 0x%02x", first);
	*error = text;
	return false;
}

} // namespace

const char *ConsoleButtonName(uint32_t button)
{
	for(const ButtonName &b : BUTTON_NAMES)
	{
		if(b.button == button)
			return b.name;
	}
	return "?";
}

bool ConsoleState::operator==(const ConsoleState &o) const
{
	if(buttons != o.buttons || l2 != o.l2 || r2 != o.r2 || left_x != o.left_x || left_y != o.left_y
		|| right_x != o.right_x || right_y != o.right_y)
		return false;
	for(int i = 0; i < 2; i++)
	{
		if(touches[i].down != o.touches[i].down)
			return false;
		if(touches[i].down && (touches[i].id != o.touches[i].id || touches[i].x != o.touches[i].x || touches[i].y != o.touches[i].y))
			return false;
	}
	return true;
}

void MockConsole::Reset()
{
	*this = MockConsole();
}

void MockConsole::Note(const std::string &text)
{
	recent.push_back(text);
	while(recent.size() > 40)
		recent.pop_front();
}

bool MockConsole::Receive(const WirePacket &packet, std::string *error)
{
	std::string local;
	if(!error)
		error = &local;
	bool ok = false;
	if(packet.type == WirePacket::State)
		ok = ReceiveState(packet, error);
	else if(packet.type == WirePacket::History)
		ok = ReceiveHistory(packet, error);
	else
		*error = "unknown packet type";
	if(!ok)
		bad_packets++;
	return ok;
}

bool MockConsole::ReceiveState(const WirePacket &packet, std::string *error)
{
	const std::vector<uint8_t> &buf = packet.payload;
	if(buf.size() != 0x19 && buf.size() != 0x1c)
	{
		*error = "a state packet must be 25 or 28 bytes";
		return false;
	}
	if(buf[0] != 0xa0)
	{
		*error = "a state packet must start with a0";
		return false;
	}
	if(buf.size() == 0x1c && (buf[0x19] != 0x00 || buf[0x1a] != 0x00 || buf[0x1b] != 0x01))
	{
		*error = "a PS5 state packet must end with 00 00 01";
		return false;
	}
	state_packets++;
	last_state_payload = buf;
	// a packet older than the newest one seen is out of date (packets can arrive out of order)
	if(have_state_seq && static_cast<int16_t>(packet.seq - state_seq) < 0)
		return true;
	have_state_seq = true;
	state_seq = packet.seq;
	state.left_x = ReadBigEndian16(buf, 0x11);
	state.left_y = ReadBigEndian16(buf, 0x13);
	state.right_x = ReadBigEndian16(buf, 0x15);
	state.right_y = ReadBigEndian16(buf, 0x17);
	return true;
}

bool MockConsole::ReceiveHistory(const WirePacket &packet, std::string *error)
{
	// read every event first: a packet that does not parse changes nothing
	std::vector<Event> events; // newest first, as sent
	size_t pos = 0;
	while(pos < packet.payload.size())
	{
		Event event;
		if(!ParseEvent(packet.payload, &pos, &event, error))
			return false;
		events.push_back(event);
	}
	if(events.size() != packet.event_count)
	{
		*error = "the packet does not hold the number of events it says";
		return false;
	}
	history_packets++;
	last_history_payload = packet.payload;

	size_t take = events.size();
	if(have_history_seq)
	{
		const int16_t moved = static_cast<int16_t>(packet.seq - history_seq);
		if(moved <= 0)
		{
			repeats_ignored++;
			return true;
		}
		if(static_cast<size_t>(moved) < take)
			take = static_cast<size_t>(moved);
		else if(static_cast<size_t>(moved) > events.size())
			events_lost += static_cast<size_t>(moved) - events.size();
	}
	have_history_seq = true;
	history_seq = packet.seq;

	// the new events, oldest first
	for(size_t i = take; i-- > 0;)
	{
		const Event &event = events[i];
		char text[64];
		switch(event.kind)
		{
			case Event::Button:
				if(event.value)
					state.buttons |= event.button;
				else
					state.buttons &= ~event.button;
				std::snprintf(text, sizeof(text), "%s %s", ConsoleButtonName(event.button), event.value ? "pressed" : "released");
				break;
			case Event::L2:
				state.l2 = event.value;
				std::snprintf(text, sizeof(text), "L2 %d", event.value);
				break;
			case Event::R2:
				state.r2 = event.value;
				std::snprintf(text, sizeof(text), "R2 %d", event.value);
				break;
			case Event::TouchDown:
			case Event::TouchUp:
			{
				// a finger keeps its slot while it is down; a new finger takes a free slot
				int slot = -1;
				for(int t = 0; t < 2; t++)
				{
					if(state.touches[t].down && state.touches[t].id == event.touch_id)
						slot = t;
				}
				for(int t = 0; t < 2 && slot < 0; t++)
				{
					if(!state.touches[t].down)
						slot = t;
				}
				if(slot >= 0)
				{
					state.touches[slot].down = event.kind == Event::TouchDown;
					state.touches[slot].id = event.touch_id;
					state.touches[slot].x = event.x;
					state.touches[slot].y = event.y;
				}
				std::snprintf(text, sizeof(text), "touch %d %s at %d, %d", event.touch_id,
					event.kind == Event::TouchDown ? "down" : "up", event.x, event.y);
				break;
			}
		}
		events_applied++;
		Note(text);
	}
	return true;
}

} // namespace kbm
