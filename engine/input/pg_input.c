#include "engine/input/pg_input.h"

#include <string.h>

#include "engine/core/pg_math.h"

#ifdef __XSDK__
#include "xsdk/kernel.h"
#include "xsdk/xam.h"
#endif

static uint16_t s_prev_buttons[PG_MAX_LOCAL_PLAYERS];
static bool s_prev_fire[PG_MAX_LOCAL_PLAYERS];
static float s_rumble_timer[PG_MAX_LOCAL_PLAYERS];

#ifdef __XSDK__
static void norm_stick_pair(int16_t rx, int16_t ry, float dead, float *ox, float *oy)
{
	const float fx = (float)rx;
	const float fy = (float)ry;
	const float len = sqrtf(fx * fx + fy * fy);
	if (len < dead) {
		*ox = 0.0f;
		*oy = 0.0f;
		return;
	}
	const float nx = fx / len;
	const float ny = fy / len;
	const float mag = pg_clampf((len - dead) / (32767.0f - dead), 0.0f, 1.0f);
	// Mild quadratic curve for fine FPS aiming near center, fast turn at full lock.
	const float curved = mag * 0.45f + mag * mag * 0.55f;
	*ox = pg_clampf(nx * curved, -1.0f, 1.0f);
	*oy = pg_clampf(ny * curved, -1.0f, 1.0f);
}
#endif

#ifndef __XSDK__
// Host keyboard/mouse state for desktop preview & automated tests.
static struct {
	bool w, a, s, d;
	bool space, r, e, q, f, enter, esc, tab;
	bool up, down, left, right;
	bool k1, k2, k3, k4;
	bool lmb, rmb;
	float mdx, mdy;
} s_host;

void pg_input_host_feed_event(int key_action, bool down)
{
	switch (key_action) {
		case 1: s_host.w = down; break;
		case 2: s_host.s = down; break;
		case 3: s_host.a = down; break;
		case 4: s_host.d = down; break;
		case 5: s_host.space = down; break;
		case 6: s_host.r = down; break;
		case 7: s_host.e = down; break;
		case 8: s_host.q = down; break;
		case 9: s_host.f = down; break;
		case 10: s_host.enter = down; break;
		case 11: s_host.esc = down; break;
		case 12: s_host.tab = down; break;
		case 13: s_host.up = down; break;
		case 14: s_host.down = down; break;
		case 15: s_host.left = down; break;
		case 16: s_host.right = down; break;
		case 17: s_host.k1 = down; break;
		case 18: s_host.k2 = down; break;
		case 19: s_host.k3 = down; break;
		case 20: s_host.k4 = down; break;
		default: break;
	}
}

void pg_input_host_feed_mouse(float dx, float dy, bool left_down, bool right_down)
{
	s_host.mdx += dx;
	s_host.mdy += dy;
	s_host.lmb = left_down;
	s_host.rmb = right_down;
}
#endif

void pg_input_init(void)
{
	memset(s_prev_buttons, 0, sizeof(s_prev_buttons));
	memset(s_prev_fire, 0, sizeof(s_prev_fire));
	memset(s_rumble_timer, 0, sizeof(s_rumble_timer));
}

void pg_input_set_rumble(int32_t pad_idx, float left_motor, float right_motor)
{
	if (pad_idx < 0 || pad_idx >= PG_MAX_LOCAL_PLAYERS)
		return;
#ifdef __XSDK__
	INPUT_VIBRATION vib;
	vib.left_motor_speed = (uint16_t)(pg_clampf(left_motor, 0.0f, 1.0f) * 65535.0f);
	vib.right_motor_speed = (uint16_t)(pg_clampf(right_motor, 0.0f, 1.0f) * 65535.0f);
	(void)XamInputSetState((uint32_t)pad_idx, 0, &vib);
#else
	(void)left_motor;
	(void)right_motor;
#endif
	s_rumble_timer[pad_idx] = (left_motor > 0.01f || right_motor > 0.01f) ? 0.12f : 0.0f;
}

void pg_input_clear_rumble(void)
{
	for (int32_t i = 0; i < PG_MAX_LOCAL_PLAYERS; i++)
		pg_input_set_rumble(i, 0.0f, 0.0f);
}

void pg_input_poll(PgPadState pads[PG_MAX_LOCAL_PLAYERS], float dt)
{
	for (int32_t i = 0; i < PG_MAX_LOCAL_PLAYERS; i++) {
		memset(&pads[i], 0, sizeof(PgPadState));

		if (s_rumble_timer[i] > 0.0f) {
			s_rumble_timer[i] -= dt;
			if (s_rumble_timer[i] <= 0.0f)
				pg_input_set_rumble(i, 0.0f, 0.0f);
		}

#ifdef __XSDK__
		INPUT_STATE st = { 0 };
		if (XamInputGetState((uint32_t)i, 0, &st) == ERROR_SUCCESS) {
			const uint16_t btn = st.gamepad.buttons;
			const uint16_t edge = (uint16_t)(btn & ~s_prev_buttons[i]);
			pads[i].connected = true;
			// Radial deadzones: official XInput move deadzone, slightly wider look deadzone to stop worn-stick drift.
			norm_stick_pair(st.gamepad.thumb_lx, st.gamepad.thumb_ly, 8689.0f, &pads[i].move_x, &pads[i].move_y);
			norm_stick_pair(st.gamepad.thumb_rx, st.gamepad.thumb_ry, 10500.0f, &pads[i].look_x, &pads[i].look_y);
			pads[i].trigger_l = (float)st.gamepad.left_trigger / 255.0f;
			pads[i].trigger_r = (float)st.gamepad.right_trigger / 255.0f;

			pads[i].fire_held = (st.gamepad.right_trigger > 80);
			pads[i].fire_pressed = pads[i].fire_held && !s_prev_fire[i];
			pads[i].ads_held = (st.gamepad.left_trigger > 80);
			pads[i].jump_pressed = (edge & INPUT_GAMEPAD_A) != 0;
			pads[i].reload_pressed = (edge & INPUT_GAMEPAD_X) != 0;
			pads[i].next_wpn_pressed = (edge & (INPUT_GAMEPAD_Y | INPUT_GAMEPAD_RIGHT_SHOULDER)) != 0;
			pads[i].prev_wpn_pressed = (edge & INPUT_GAMEPAD_LEFT_SHOULDER) != 0;
			pads[i].melee_pressed = (edge & INPUT_GAMEPAD_B) != 0;
			pads[i].start_pressed = (edge & INPUT_GAMEPAD_START) != 0;
			pads[i].back_held = (btn & INPUT_GAMEPAD_BACK) != 0;
			pads[i].back_pressed = (edge & INPUT_GAMEPAD_BACK) != 0;
			pads[i].a_pressed = (edge & INPUT_GAMEPAD_A) != 0;
			pads[i].b_pressed = (edge & INPUT_GAMEPAD_B) != 0;
			pads[i].x_pressed = (edge & INPUT_GAMEPAD_X) != 0;
			pads[i].y_pressed = (edge & INPUT_GAMEPAD_Y) != 0;
			pads[i].dpad_up_pressed = (edge & INPUT_GAMEPAD_DPAD_UP) != 0;
			pads[i].dpad_down_pressed = (edge & INPUT_GAMEPAD_DPAD_DOWN) != 0;
			pads[i].dpad_left_pressed = (edge & INPUT_GAMEPAD_DPAD_LEFT) != 0;
			pads[i].dpad_right_pressed = (edge & INPUT_GAMEPAD_DPAD_RIGHT) != 0;

			s_prev_buttons[i] = btn;
			s_prev_fire[i] = pads[i].fire_held;
		} else {
			s_prev_buttons[i] = 0;
			s_prev_fire[i] = false;
		}
#else
		if (i == 0) {
			uint16_t btn = 0;
			if (s_host.space || s_host.enter) btn |= 0x1000;
			if (s_host.esc) btn |= 0x0010;
			if (s_host.tab) btn |= 0x0020;
			if (s_host.r) btn |= 0x4000;
			if (s_host.e) btn |= 0x8000;
			if (s_host.q) btn |= 0x0100;
			if (s_host.f) btn |= 0x2000;
			if (s_host.up || s_host.k1) btn |= 0x0001;
			if (s_host.down || s_host.k2) btn |= 0x0002;
			if (s_host.left || s_host.k3) btn |= 0x0004;
			if (s_host.right || s_host.k4) btn |= 0x0008;

			const uint16_t edge = (uint16_t)(btn & ~s_prev_buttons[0]);
			pads[0].connected = true;
			pads[0].move_x = (s_host.d ? 1.0f : 0.0f) - (s_host.a ? 1.0f : 0.0f);
			pads[0].move_y = (s_host.w ? 1.0f : 0.0f) - (s_host.s ? 1.0f : 0.0f);
			pads[0].look_x = pg_clampf(s_host.mdx * 0.08f, -1.0f, 1.0f);
			pads[0].look_y = pg_clampf(-s_host.mdy * 0.08f, -1.0f, 1.0f);
			s_host.mdx = 0.0f;
			s_host.mdy = 0.0f;
			pads[0].trigger_l = s_host.rmb ? 1.0f : 0.0f;
			pads[0].trigger_r = s_host.lmb ? 1.0f : 0.0f;
			pads[0].fire_held = s_host.lmb;
			pads[0].fire_pressed = s_host.lmb && !s_prev_fire[0];
			pads[0].ads_held = s_host.rmb;
			pads[0].jump_pressed = (edge & 0x1000) != 0;
			pads[0].reload_pressed = (edge & 0x4000) != 0;
			pads[0].next_wpn_pressed = (edge & 0x8000) != 0;
			pads[0].prev_wpn_pressed = (edge & 0x0100) != 0;
			pads[0].melee_pressed = (edge & 0x2000) != 0;
			pads[0].start_pressed = (edge & 0x0010) != 0;
			pads[0].back_held = (btn & 0x0020) != 0;
			pads[0].back_pressed = (edge & 0x0020) != 0;
			pads[0].a_pressed = (edge & 0x1000) != 0;
			pads[0].b_pressed = (edge & 0x2000) != 0;
			pads[0].x_pressed = (edge & 0x4000) != 0;
			pads[0].y_pressed = (edge & 0x8000) != 0;
			pads[0].dpad_up_pressed = (edge & 0x0001) != 0;
			pads[0].dpad_down_pressed = (edge & 0x0002) != 0;
			pads[0].dpad_left_pressed = (edge & 0x0004) != 0;
			pads[0].dpad_right_pressed = (edge & 0x0008) != 0;

			s_prev_buttons[0] = btn;
			s_prev_fire[0] = pads[0].fire_held;
		}
#endif
	}
}
