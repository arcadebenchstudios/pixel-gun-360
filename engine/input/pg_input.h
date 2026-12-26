#ifndef PG_INPUT_H
#define PG_INPUT_H

#include <stdbool.h>
#include <stdint.h>

#include "engine/core/pg_types.h"

typedef struct {
	bool connected;
	float move_x;      // -1..1 (left/right)
	float move_y;      // -1..1 (down/up -> back/forward)
	float look_x;      // -1..1 (turn left/right)
	float look_y;      // -1..1 (look down/up)
	float trigger_l;   // 0..1 (ADS / scope)
	float trigger_r;   // 0..1 (fire)

	bool fire_held;
	bool fire_pressed;
	bool ads_held;
	bool jump_pressed;
	bool reload_pressed;
	bool next_wpn_pressed;
	bool prev_wpn_pressed;
	bool melee_pressed;
	bool start_pressed;
	bool back_held;
	bool back_pressed;
	bool a_pressed;
	bool b_pressed;
	bool x_pressed;
	bool y_pressed;
	bool dpad_up_pressed;
	bool dpad_down_pressed;
	bool dpad_left_pressed;
	bool dpad_right_pressed;
} PgPadState;

void pg_input_init(void);
void pg_input_poll(PgPadState pads[PG_MAX_LOCAL_PLAYERS], float dt);
void pg_input_set_rumble(int32_t pad_idx, float left_motor, float right_motor);
void pg_input_clear_rumble(void);

// Used by host SDL2 backend to push keyboard/mouse state into pad 0 when no gamepad is attached.
void pg_input_host_feed_event(int key_action, bool down);
void pg_input_host_feed_mouse(float dx, float dy, bool left_down, bool right_down);

#endif
