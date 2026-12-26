#ifndef PG_MULTIPLAYER_H
#define PG_MULTIPLAYER_H

#include <stdint.h>

#include "engine/core/pg_types.h"
#include "engine/input/pg_input.h"

typedef struct {
	int32_t local_count;                     // Active local human players: 1, 2, 3, or 4
	int32_t bot_count;                       // Bots filling remaining slots: 0..6
	int32_t pad_for_player[PG_MAX_LOCAL_PLAYERS]; // Controller index (0..3) or -1
	bool pad_connected[PG_MAX_LOCAL_PLAYERS];
	bool invert_y[PG_MAX_LOCAL_PLAYERS];
	float sensitivity;                       // 0.65 low, 1.0 med, 1.45 high
	int32_t kill_limit;                      // 10, 15, 25
	int32_t time_limit_sec;                  // 120, 180, 300
} PgSessionConfig;

void pg_mp_init_config(PgSessionConfig *cfg);
void pg_mp_refresh_pads(PgSessionConfig *cfg, const PgPadState pads[PG_MAX_LOCAL_PLAYERS]);
void pg_mp_set_local_count(PgSessionConfig *cfg, int32_t count);

// Computes split-screen pixel viewports for ANY local player count 1..4 at ANY resolution (1280x720, 640x480, etc.).
PgViewport pg_mp_viewport(int32_t player_idx, int32_t player_count, uint32_t screen_w, uint32_t screen_h);

#endif
