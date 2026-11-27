// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// The chiaki-ng side of the mock wire (see kbmmockconsole.h).
//
// It builds the packets with the library functions the real feedback sender
// (lib/src/feedbacksender.c) calls: chiaki_feedback_history_buffer_record_state() and
// chiaki_feedback_history_buffer_format() for buttons, triggers and the touchpad, and
// chiaki_feedback_state_format_v12() for the sticks. The numbering and the repeats follow
// that file as well. What a real session adds on top, and this does not, is the network
// layer: the Takion header, the encryption and the UDP socket.

#include "kbmmockconsole.h"

#include <chiaki/controller.h>
#include <chiaki/feedback.h>

namespace kbm
{

namespace
{

// lib/src/feedbacksender.c: FEEDBACK_HISTORY_BUFFER_SIZE, FEEDBACK_HISTORY_RESEND_EVENT_COUNT,
// feedback_history_tail_ms and FEEDBACK_STATE_TIMEOUT_MAX_MS
const size_t HISTORY_BUFFER_SIZE = 0x10;
const size_t HISTORY_RESEND_EVENT_COUNT = 0x8;
const uint64_t HISTORY_TAIL_MS[] = { 20, 50, 100, 200 };
const unsigned HISTORY_TAIL_COUNT = sizeof(HISTORY_TAIL_MS) / sizeof(HISTORY_TAIL_MS[0]);
const uint64_t STATE_REPEAT_MS = 200;

bool SameSticksAndMotion(const ChiakiControllerState &a, const ChiakiControllerState &b)
{
	return a.left_x == b.left_x && a.left_y == b.left_y && a.right_x == b.right_x && a.right_y == b.right_y
		&& a.gyro_x == b.gyro_x && a.gyro_y == b.gyro_y && a.gyro_z == b.gyro_z
		&& a.accel_x == b.accel_x && a.accel_y == b.accel_y && a.accel_z == b.accel_z
		&& a.orient_x == b.orient_x && a.orient_y == b.orient_y && a.orient_z == b.orient_z && a.orient_w == b.orient_w;
}

} // namespace

WireSender::WireSender(Sink sink_) : sink(std::move(sink_)), prev(new ChiakiControllerState), history(new ChiakiFeedbackHistoryBuffer)
{
	chiaki_controller_state_set_idle(prev);
	chiaki_feedback_history_buffer_init(history, HISTORY_BUFFER_SIZE);
}

WireSender::~WireSender()
{
	chiaki_feedback_history_buffer_fini(history);
	delete history;
	delete prev;
}

void WireSender::EventPushed(void *user)
{
	// feedback_sender_history_event_pushed() and feedback_sender_flush_history_locked():
	// every event takes the next number, and a packet with the events so far goes out
	WireSender *self = static_cast<WireSender *>(user);
	self->history_seq++;

	uint8_t buf[HISTORY_BUFFER_SIZE * CHIAKI_HISTORY_EVENT_SIZE_MAX];
	size_t size = sizeof(buf);
	if(chiaki_feedback_history_buffer_format(self->history, buf, &size) != CHIAKI_ERR_SUCCESS)
		return;
	WirePacket packet;
	packet.type = WirePacket::History;
	packet.seq = static_cast<uint16_t>(self->history_seq - 1); // the number of the newest event
	packet.event_count = static_cast<uint8_t>(self->history->len);
	packet.payload.assign(buf, buf + size);
	self->last_history = packet;
	self->have_history = true;
	self->last_history_ms = self->now_ms;
	self->tail_resends = 0;
	if(self->history->len > HISTORY_RESEND_EVENT_COUNT)
		self->history->len = HISTORY_RESEND_EVENT_COUNT;
	if(self->sink)
		self->sink(packet);
}

void WireSender::SendState()
{
	// feedback_sender_send_state(): sticks and motion
	ChiakiFeedbackState feedback;
	feedback.left_x = prev->left_x;
	feedback.left_y = prev->left_y;
	feedback.right_x = prev->right_x;
	feedback.right_y = prev->right_y;
	feedback.gyro_x = prev->gyro_x;
	feedback.gyro_y = prev->gyro_y;
	feedback.gyro_z = prev->gyro_z;
	feedback.accel_x = prev->accel_x;
	feedback.accel_y = prev->accel_y;
	feedback.accel_z = prev->accel_z;
	feedback.orient_x = prev->orient_x;
	feedback.orient_y = prev->orient_y;
	feedback.orient_z = prev->orient_z;
	feedback.orient_w = prev->orient_w;

	uint8_t buf[CHIAKI_FEEDBACK_STATE_BUF_SIZE_V12];
	chiaki_feedback_state_format_v12(buf, &feedback);
	WirePacket packet;
	packet.type = WirePacket::State;
	packet.seq = state_seq++;
	packet.payload.assign(buf, buf + sizeof(buf));
	state_sent = true;
	last_state_ms = now_ms;
	if(sink)
		sink(packet);
}

void WireSender::Send(const ChiakiControllerState &state)
{
	const ChiakiControllerState before = *prev;
	*prev = state;
	// chiaki_feedback_sender_set_controller_state(): button, trigger and touchpad changes
	// become history events
	chiaki_feedback_history_buffer_record_state(history, nullptr, &before, prev, &WireSender::EventPushed, this);
	// the sender thread: a state packet when sticks or motion changed
	if(!state_sent || !SameSticksAndMotion(before, *prev))
		SendState();
}

void WireSender::Tick(uint64_t now)
{
	now_ms = now;
	if(have_history && tail_resends < HISTORY_TAIL_COUNT && now_ms >= last_history_ms + HISTORY_TAIL_MS[tail_resends])
	{
		tail_resends++;
		if(sink)
			sink(last_history); // the same packet again, with the same number
	}
	if(state_sent && now_ms >= last_state_ms + STATE_REPEAT_MS)
		SendState();
}

} // namespace kbm
