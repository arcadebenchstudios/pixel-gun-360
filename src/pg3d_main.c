#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __XSDK__
#include "xsdk/kernel.h"
#include "xsdk/log.h"
#else
#include <SDL2/SDL.h>
#endif

#include "engine/filesystem/pg_io.h"
#include "engine/input/pg_input.h"
#include "src/pg3d_audio.h"
#include "src/pg3d_data.h"
#include "src/pg3d_render.h"
#include "src/pg3d_sim.h"

static Pg3dAssets s_assets;
static Pg3dGame s_game;
static PgPadState s_pads[PG_MAX_LOCAL_PLAYERS];

#ifdef __XSDK__
static uint64_t ticks_now(void) { uint64_t t = 0; KeQuerySystemTime(&t); return t; }
static float ticks_to_sec(uint64_t d) { return (float)d * 1e-7f; }
static const char *default_data_dir(void) { return "game:\\data"; }
#else
static uint64_t ticks_now(void) { return (uint64_t)SDL_GetPerformanceCounter(); }
static float ticks_to_sec(uint64_t d) { return (float)d / (float)SDL_GetPerformanceFrequency(); }
static const char *default_data_dir(void) { return "build/data"; }

extern void pg3d_host_set_screenshot(const char *path, int32_t target_frame);
extern void pg3d_host_set_window_only(bool headless_shot);
#endif

static void sync_level_if_needed(void)
{
	if (!s_game.request_level_reload)
		return;
	const int32_t idx = s_game.current_level;
	pg_log("main: loading original PG3D-2.7 level %d...", idx);
	if (!pg3d_assets_load_level(&s_assets, idx)) {
		pg_log("main: ERROR failed to load level_%d.bin", idx);
		s_game.request_level_reload = false;
		return;
	}
	if (!pg3d_render_upload_level(&s_assets)) {
		pg_log("main: ERROR failed to upload level_%d.bin to GPU", idx);
	}
	// Reset reload flag; PG3D_SCENE_LOADING automatically spawns players & starts music once loaded.
	s_game.request_level_reload = false;
	pg_log("main: level %d (%s) ready: %u tex, %u batches, %u tri_col, %u box_col, %u zones",
		idx, s_assets.active_level.name,
		(unsigned)s_assets.active_level.tex_count,
		(unsigned)s_assets.active_level.batch_count,
		(unsigned)s_assets.active_level.tri_col_count,
		(unsigned)s_assets.active_level.box_col_count,
		(unsigned)s_assets.active_level.enemy_zone_count);
}

int main(int argc, char **argv)
{
#ifdef __XSDK__
	// xsdk CRT (start.c) already opened game:\pixelgun360.log; do NOT call xsdk_log_open() again!
	pg_log("=== Pixel Gun 3D 2.7/2.8 Native Xbox 360 Port (log: %s) ===", xsdk_log_path() ? xsdk_log_path() : "none");
	(void)argc;
	(void)argv;
	const char *data_dir = default_data_dir();
#else
	const char *data_dir = default_data_dir();
	int32_t cli_level = 0;
	int32_t cli_players = 1;
	bool cli_menu = false;
	bool cli_lobby = false;
	bool cli_loading = false;
	bool cli_pvp = false;
	bool cli_ctf = false;
	int32_t cli_bots = 4;
	bool cli_unlock = false;
	bool cli_play = false;
	int32_t cli_weapon = -1;
	int32_t cli_frames = 0;
	const char *cli_shot = NULL;
	int32_t cli_shot_frame = 0;
	Pg3dLang cli_lang = PG3D_LANG_EN;

	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--data") == 0 && i + 1 < argc) data_dir = argv[++i];
		else if (strcmp(argv[i], "--level") == 0 && i + 1 < argc) cli_level = atoi(argv[++i]);
		else if (strcmp(argv[i], "--players") == 0 && i + 1 < argc) cli_players = atoi(argv[++i]);
		else if (strcmp(argv[i], "--weapon") == 0 && i + 1 < argc) cli_weapon = atoi(argv[++i]);
		else if (strcmp(argv[i], "--menu") == 0) cli_menu = true;
		else if (strcmp(argv[i], "--lobby") == 0) cli_lobby = true;
		else if (strcmp(argv[i], "--loading") == 0) cli_loading = true;
		else if (strcmp(argv[i], "--play") == 0) cli_play = true;
		else if (strcmp(argv[i], "--pvp") == 0 || strcmp(argv[i], "--dm") == 0) cli_pvp = true;
		else if (strcmp(argv[i], "--ctf") == 0) cli_ctf = true;
		else if (strcmp(argv[i], "--bots") == 0 && i + 1 < argc) cli_bots = atoi(argv[++i]);
		else if (strcmp(argv[i], "--unlock") == 0) cli_unlock = true;
		else if (strcmp(argv[i], "--frames") == 0 && i + 1 < argc) cli_frames = atoi(argv[++i]);
		else if (strcmp(argv[i], "--screenshot") == 0 && i + 1 < argc) cli_shot = argv[++i];
		else if (strcmp(argv[i], "--shot-frame") == 0 && i + 1 < argc) cli_shot_frame = atoi(argv[++i]);
		else if (strcmp(argv[i], "--lang") == 0 && i + 1 < argc) {
			const char *lg = argv[++i];
			if (strcmp(lg, "pt") == 0 || strcmp(lg, "pt-br") == 0 || strcmp(lg, "pt_br") == 0) cli_lang = PG3D_LANG_PT_BR;
			else if (strcmp(lg, "ru") == 0) cli_lang = PG3D_LANG_RU;
			else cli_lang = PG3D_LANG_EN;
		}
	}
	if (cli_shot) {
		pg3d_host_set_screenshot(cli_shot, cli_shot_frame > 0 ? cli_shot_frame : (cli_frames > 1 ? cli_frames - 1 : 4));
		pg3d_host_set_window_only(true);
	}
	pg_log("=== Pixel Gun 3D 2.7 Port (Host Preview) data=%s ===", data_dir);
#endif

	if (!pg3d_assets_load_core(&s_assets, data_dir)) {
		pg_log("main: FATAL could not load core PG3D-2.7 packs from %s", data_dir);
		return 1;
	}
	pg_log("main: core loaded (%d levels, %u audio, %u ui, %u weapons, %u enemies, %u skins)",
		s_assets.level_count, (unsigned)s_assets.audio_count, (unsigned)s_assets.ui_count,
		(unsigned)s_assets.weapon_count, (unsigned)s_assets.enemy_count, (unsigned)s_assets.skin_count);

	pg_input_init();
	if (!pg3d_audio_init(&s_assets))
		pg_log("main: audio init failed (continuing silent)");

	if (!pg3d_render_init(&s_assets)) {
		pg_log("main: FATAL render init failed");
		pg3d_audio_shutdown();
		pg3d_assets_free_all(&s_assets);
		return 2;
	}

	pg3d_sim_init(&s_game, &s_assets);
	s_game.current_level = 0;
	s_game.request_level_reload = true;

#ifndef __XSDK__
	if (cli_players < 1) cli_players = 1;
	if (cli_players > PG_MAX_LOCAL_PLAYERS) cli_players = PG_MAX_LOCAL_PLAYERS;
	s_game.local_players = cli_players;
	s_game.mode = cli_ctf ? PG3D_MODE_CTF : (cli_pvp ? PG3D_MODE_DM : PG3D_MODE_COOP);
	s_game.pvp_mode = (s_game.mode != PG3D_MODE_COOP);
	s_game.bot_count = cli_bots;
	s_game.unlock_all_weapons = cli_unlock;
	s_game.lang = cli_lang;
	if (cli_level < 0) cli_level = 0;
	if (cli_level >= s_assets.level_count) cli_level = s_assets.level_count - 1;
	s_game.current_level = cli_level;
	s_game.request_level_reload = true;
#endif

	// Load initial level (Cemetery by default, matching PG3D-2.7 campaign order).
	sync_level_if_needed();

#ifndef __XSDK__
	if (cli_menu) {
		s_game.scene = PG3D_SCENE_MENU;
	} else if (cli_lobby) {
		s_game.scene = PG3D_SCENE_LOBBY;
	} else if (cli_loading) {
		s_game.scene = PG3D_SCENE_LOADING;
		s_game.loading_timer = 5.0f;
	} else if (cli_play) {
		pg3d_sim_start_campaign(&s_game, cli_level);
		s_game.request_level_reload = false;
		s_game.loading_timer = 0.0f;
		PgPadState empty[PG_MAX_LOCAL_PLAYERS];
		memset(empty, 0, sizeof(empty));
		pg3d_sim_update(&s_game, empty, 1.0f / 30.0f);
		if (cli_weapon >= 0 && cli_weapon < (int32_t)s_assets.weapon_count) {
			for (int32_t p = 0; p < s_game.local_players; p++) {
				s_game.players[p].owned[cli_weapon] = true;
				s_game.players[p].cur_weapon = cli_weapon;
			}
		}
		// Give a brief simulation warmup so waves of real zombies appear in screenshots!
		for (int w = 0; w < 90; w++) {
			pg3d_sim_update(&s_game, empty, 1.0f / 30.0f);
		}
	}
#endif

	uint64_t prev_t = ticks_now();
	uint64_t fps_t = prev_t;
	uint32_t fps_frames = 0;
	uint32_t fps_display = 30;
	int32_t frame_count = 0;

	while (!s_game.request_quit && !pg3d_render_should_quit()) {
		const uint64_t now = ticks_now();
		float dt = ticks_to_sec(now - prev_t);
		prev_t = now;
		if (dt < 0.001f) dt = 0.001f;
		if (dt > 0.05f)  dt = 0.05f;

		pg_input_poll(s_pads, dt);
		pg3d_sim_update(&s_game, s_pads, dt);
		sync_level_if_needed();

		if (!pg3d_render_frame(&s_game, s_pads, fps_display)) {
			pg_log("main: render_frame returned false, exiting");
			break;
		}

		fps_frames++;
		frame_count++;
		if (ticks_to_sec(now - fps_t) >= 0.5f) {
			fps_display = (uint32_t)((float)fps_frames / ticks_to_sec(now - fps_t) + 0.5f);
			fps_frames = 0;
			fps_t = now;
		}

#ifndef __XSDK__
		if (cli_frames > 0 && frame_count >= cli_frames)
			break;
#endif
	}

	pg_log("main: shutting down after %d frames (audio played=%u silent=%u)",
		frame_count, (unsigned)pg3d_audio_frames_played(), (unsigned)pg3d_audio_frames_silent());
	pg_input_clear_rumble();
	pg3d_render_shutdown();
	pg3d_audio_shutdown();
	pg3d_assets_free_all(&s_assets);
	return 0;
}
