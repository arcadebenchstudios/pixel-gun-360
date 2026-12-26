#include "game/multiplayer/pg_multiplayer.h"

#include "engine/core/pg_math.h"

void pg_mp_init_config(PgSessionConfig *cfg)
{
	cfg->local_count = 1;
	cfg->bot_count = 5;
	for (int32_t i = 0; i < PG_MAX_LOCAL_PLAYERS; i++) {
		cfg->pad_for_player[i] = i;
		cfg->pad_connected[i] = false;
		cfg->invert_y[i] = false;
	}
	cfg->sensitivity = 1.0f;
	cfg->kill_limit = 15;
	cfg->time_limit_sec = 180;
}

void pg_mp_refresh_pads(PgSessionConfig *cfg, const PgPadState pads[PG_MAX_LOCAL_PLAYERS])
{
	for (int32_t i = 0; i < PG_MAX_LOCAL_PLAYERS; i++)
		cfg->pad_connected[i] = pads[i].connected;
}

void pg_mp_set_local_count(PgSessionConfig *cfg, int32_t count)
{
	cfg->local_count = pg_clampi(count, 1, PG_MAX_LOCAL_PLAYERS);
	// Default smart assignment: player i uses controller i.
	for (int32_t i = 0; i < PG_MAX_LOCAL_PLAYERS; i++) {
		if (cfg->pad_for_player[i] < 0 || cfg->pad_for_player[i] >= PG_MAX_LOCAL_PLAYERS)
			cfg->pad_for_player[i] = i;
	}
	// Ensure total fighters stay within PG_MAX_FIGHTERS.
	if (cfg->local_count + cfg->bot_count > PG_MAX_FIGHTERS)
		cfg->bot_count = PG_MAX_FIGHTERS - cfg->local_count;
}

PgViewport pg_mp_viewport(int32_t player_idx, int32_t player_count, uint32_t screen_w, uint32_t screen_h)
{
	PgViewport vp = { 0, 0, screen_w, screen_h };
	const uint32_t hw = screen_w / 2;
	const uint32_t hh = screen_h / 2;

	if (player_count <= 1) {
		return vp;
	}
	if (player_count == 2) {
		// Horizontal split (top / bottom) preserves wide horizontal FOV on 16:9 TVs.
		vp.x = 0;
		vp.w = screen_w;
		vp.y = (player_idx == 0) ? 0 : hh;
		vp.h = (player_idx == 0) ? hh : (screen_h - hh);
		return vp;
	}
	if (player_count == 3) {
		// P1 wide top half, P2 bottom-left, P3 bottom-right (100% screen utilization).
		if (player_idx == 0) {
			vp.x = 0;
			vp.y = 0;
			vp.w = screen_w;
			vp.h = hh;
		} else if (player_idx == 1) {
			vp.x = 0;
			vp.y = hh;
			vp.w = hw;
			vp.h = screen_h - hh;
		} else {
			vp.x = hw;
			vp.y = hh;
			vp.w = screen_w - hw;
			vp.h = screen_h - hh;
		}
		return vp;
	}
	// 4 players: classic 2x2 grid.
	const int32_t col = player_idx & 1;
	const int32_t row = (player_idx >> 1) & 1;
	vp.x = col ? hw : 0;
	vp.w = col ? (screen_w - hw) : hw;
	vp.y = row ? hh : 0;
	vp.h = row ? (screen_h - hh) : hh;
	return vp;
}
