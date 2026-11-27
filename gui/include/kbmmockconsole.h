// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// A stand-in for the console, for testing keyboard and mouse play without a PS5.
//
//   keys and mouse -> KbmInput -> controller state
//        -> kbm::WireSender   the chiaki-ng side: builds the packets with the same library
//                             functions the real feedback sender uses
//        -> kbm::WirePacket   the bytes that would be handed to the network layer
//        -> kbm::MockConsole  the console side: sees only those bytes and decodes them itself
//        -> the mock game     moves only by what the mock console decoded
//
// MockConsole does not include any chiaki-ng header and shares no table with the code that
// builds the packets: it has its own description of the packet layout, the way a console has.
// What this does not cover: the network layer (Takion), its encryption, and the real console.

#ifndef CHIAKI_KBMMOCKCONSOLE_H
#define CHIAKI_KBMMOCKCONSOLE_H

#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <vector>

struct chiaki_controller_state_t;
struct chiaki_feedback_history_buffer_t;

namespace kbm
{

/// One packet's content as it leaves chiaki-ng's feedback sender, before the network layer
/// wraps and encrypts it.
struct WirePacket
{
	enum Type : uint8_t
	{
		State = 0,   // sticks and motion ("feedback state")
		History = 1  // button, trigger and touchpad changes, newest first ("feedback history")
	};
	Type type = State;
	uint16_t seq = 0;         // state: packet counter. history: number of the newest event
	uint8_t event_count = 0;  // history only
	std::vector<uint8_t> payload;
};

/// The chiaki-ng side of the wire.
class WireSender
{
	public:
		typedef std::function<void(const WirePacket &)> Sink;

		explicit WireSender(Sink sink);
		~WireSender();
		WireSender(const WireSender &) = delete;
		WireSender &operator=(const WireSender &) = delete;

		/// A new controller state: sends what changed, as the feedback sender does.
		void Send(const chiaki_controller_state_t &state);
		/// Call regularly with a millisecond clock. Repeats the last history packet at the
		/// feedback sender's offsets (20, 50, 100, 200 ms) and the state packet every 200 ms,
		/// as protection against a lost packet.
		void Tick(uint64_t now_ms);

	private:
		static void EventPushed(void *user);
		void SendState();

		Sink sink;
		chiaki_controller_state_t *prev;
		chiaki_feedback_history_buffer_t *history;
		uint16_t history_seq = 0;
		uint16_t state_seq = 0;
		bool state_sent = false;
		WirePacket last_history;
		bool have_history = false;
		uint64_t now_ms = 0;
		uint64_t last_history_ms = 0;
		uint64_t last_state_ms = 0;
		unsigned tail_resends = 0;
};

/// Buttons as the mock console names them (its own numbering, not chiaki-ng's).
enum ConsoleButton : uint32_t
{
	CONSOLE_DPAD_UP = 1u << 0,
	CONSOLE_DPAD_DOWN = 1u << 1,
	CONSOLE_DPAD_LEFT = 1u << 2,
	CONSOLE_DPAD_RIGHT = 1u << 3,
	CONSOLE_L1 = 1u << 4,
	CONSOLE_R1 = 1u << 5,
	CONSOLE_CROSS = 1u << 6,
	CONSOLE_CIRCLE = 1u << 7,
	CONSOLE_SQUARE = 1u << 8,
	CONSOLE_TRIANGLE = 1u << 9,
	CONSOLE_OPTIONS = 1u << 10,
	CONSOLE_CREATE = 1u << 11,
	CONSOLE_PS = 1u << 12,
	CONSOLE_L3 = 1u << 13,
	CONSOLE_R3 = 1u << 14,
	CONSOLE_TOUCHPAD = 1u << 15
};

const char *ConsoleButtonName(uint32_t button);

struct ConsoleTouch
{
	bool down = false;
	uint8_t id = 0;
	uint16_t x = 0;
	uint16_t y = 0;
};

/// What the mock console has understood so far.
struct ConsoleState
{
	uint32_t buttons = 0; // ConsoleButton bits
	uint8_t l2 = 0;       // 0 to 255
	uint8_t r2 = 0;
	int16_t left_x = 0;   // right = positive
	int16_t left_y = 0;   // down = positive
	int16_t right_x = 0;
	int16_t right_y = 0;
	ConsoleTouch touches[2];

	bool operator==(const ConsoleState &o) const;
	bool operator!=(const ConsoleState &o) const { return !(*this == o); }
};

/// The console side of the wire.
class MockConsole
{
	public:
		/// Takes one packet. Returns false and leaves the state alone when the bytes do not
		/// make sense; *error then says why.
		bool Receive(const WirePacket &packet, std::string *error = nullptr);
		void Reset();

		const ConsoleState &State() const { return state; }

		// counters, for display
		uint64_t state_packets = 0;
		uint64_t history_packets = 0;
		uint64_t events_applied = 0;
		uint64_t repeats_ignored = 0; // packets whose events had all been applied already
		uint64_t events_lost = 0;     // events that fell out of the repeat window before arriving
		uint64_t bad_packets = 0;

		/// Newest last: "Cross pressed", "R2 255", "Cross released" ...
		const std::deque<std::string> &RecentEvents() const { return recent; }
		const std::vector<uint8_t> &LastStatePayload() const { return last_state_payload; }
		const std::vector<uint8_t> &LastHistoryPayload() const { return last_history_payload; }

	private:
		bool ReceiveState(const WirePacket &packet, std::string *error);
		bool ReceiveHistory(const WirePacket &packet, std::string *error);
		void Note(const std::string &text);

		ConsoleState state;
		bool have_history_seq = false;
		uint16_t history_seq = 0;
		bool have_state_seq = false;
		uint16_t state_seq = 0;
		std::deque<std::string> recent;
		std::vector<uint8_t> last_state_payload;
		std::vector<uint8_t> last_history_payload;
};

} // namespace kbm

#endif // CHIAKI_KBMMOCKCONSOLE_H
