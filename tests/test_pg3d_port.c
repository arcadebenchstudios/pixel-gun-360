#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "game/multiplayer/pg_multiplayer.h"
#include "src/pg3d_anim.h"
#include "src/pg3d_data.h"
#include "src/pg3d_font.h"
#include "src/pg3d_loc.h"
#include "src/pg3d_sim.h"

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond, msg) do { \
	if (cond) { g_pass++; } \
	else { g_fail++; fprintf(stderr, "FAIL: %s (line %d)\n", msg, __LINE__); } \
} while (0)

static Pg3dAssets s_assets;
static Pg3dGame s_game;

int main(void)
{
	CHECK(pg3d_assets_load_core(&s_assets, "build/data"), "load core PG3D-2.7/2.8 packs");
	CHECK(s_assets.level_count == 8, "8 curated playable levels registered");
	CHECK(s_assets.weapon_count == 14, "14 weapons loaded (6 PG3D-2.7 + 8 extra)");
	CHECK(s_assets.enemy_count == 7, "7 articulated enemy rigs loaded");
	CHECK(s_assets.player_rig.part_count >= 6, "real articulated PG3D player rig loaded");
	CHECK(s_assets.player_rig.clip_count >= 1, "player rig has walk animation clip");
	CHECK(s_assets.skin_count >= 20, "level-specific enemy skins loaded");
	CHECK(s_assets.audio_count >= 28, "original audio clips loaded");
	CHECK(s_assets.ui_count == 33, "33 UI textures loaded");

	// Verify weapons & anim curves
	CHECK(strcmp(s_assets.weapons[0].name, "PIXEL GUN") == 0, "weapon 0 is PIXEL GUN");
	CHECK(s_assets.weapons[0].clip_size == 12 && s_assets.weapons[0].max_ammo == 84, "weapon 0 exact stats");
	CHECK(s_assets.weapons[6].damage == 42 && strcmp(s_assets.weapons[6].name, "AK-47") == 0, "weapon 6 is AK-47");
	CHECK(s_assets.weapons[11].damage == 220 && strcmp(s_assets.weapons[11].name, "RAILGUN") == 0, "weapon 11 is RAILGUN");
	for (uint32_t i = 0; i < s_assets.weapon_count; i++) {
		CHECK(s_assets.weapons[i].batch_count > 0 && s_assets.weapons[i].tex_count > 0, "weapon has mesh+tex");
	}

	// Verify articulated enemies are XZ-centered at (0,0) when evaluated with pg3d_eval_rig!
	const PgMat4 id = pg_mat4_identity();
	for (uint32_t i = 0; i < s_assets.enemy_count; i++) {
		const Pg3dEnemyDef *ed = &s_assets.enemies[i];
		CHECK(ed->rig.part_count >= 4, "enemy has articulated parts");
		CHECK(ed->rig.clip_count == 3, "enemy has walk/attack/dead .anim clips");
		PgMat4 pw[PG3D_MAX_PARTS];
		pg3d_eval_rig(&ed->rig, 0, 0.25f, true, &id, pw);
		// Check Body/first mesh part stays within 3m of origin (not 13.5m or 81.5m!)
		for (uint32_t p = 0; p < ed->rig.part_count; p++) {
			if (ed->rig.parts[p].batch_count > 0) {
				const float dx = pw[p].m[12], dz = pw[p].m[14];
				CHECK(sqrtf(dx*dx + dz*dz) < 3.5f, "enemy part stays centered near origin");
			}
		}
	}

	// Load and validate ALL 8 curated playable levels + verify baked lightmaps on campaign scenes!
	for (int32_t lv = 0; lv < s_assets.level_count; lv++) {
		CHECK(pg3d_assets_load_level(&s_assets, lv), "level_N.bin (PGL2) loads cleanly");
		CHECK(s_assets.active_level.batch_count > 0 && s_assets.active_level.tex_count > 0, "level has geometry+textures");
		if (lv <= 5)
			CHECK(s_assets.active_level.lm_count > 0, "campaign level has baked EXR lightmaps");
		printf("  level[%2d] %-10s batches=%3u tex=%2u lm=%u tri_col=%5u box_col=%2u zones=%2u\n",
			lv, s_assets.active_level.name,
			(unsigned)s_assets.active_level.batch_count, (unsigned)s_assets.active_level.tex_count,
			(unsigned)s_assets.active_level.lm_count, (unsigned)s_assets.active_level.tri_col_count,
			(unsigned)s_assets.active_level.box_col_count, (unsigned)s_assets.active_level.enemy_zone_count);
	}

	// Verify accurate map names & Hospital spawns INSIDE on the floor (not on top of the 3.0m roof!)
	CHECK(strcmp(s_assets.levels[3].name, "HOSPITAL") == 0, "level 3 is HOSPITAL");
	CHECK(strcmp(s_assets.levels[4].name, "GLUK") == 0, "level 4 is GLUK");
	CHECK(strcmp(s_assets.levels[5].name, "AREA 51") == 0, "level 5 is AREA 51");
	CHECK(strcmp(s_assets.levels[6].name, "ARENA") == 0, "level 6 is ARENA (clean PG3D-2.8)");
	CHECK(strcmp(s_assets.levels[7].name, "GLUK DAY") == 0, "level 7 is GLUK DAY");
	CHECK(pg3d_assets_load_level(&s_assets, 3), "load HOSPITAL");
	pg3d_sim_init(&s_game, &s_assets);
	pg3d_sim_start_campaign(&s_game, 3);
	s_game.request_level_reload = false;
	s_game.loading_timer = 0.0f;
	PgPadState hpads[4];
	memset(hpads, 0, sizeof(hpads));
	pg3d_sim_update(&s_game, hpads, 1.0f / 30.0f);
	CHECK(s_game.players[0].pos.y < 0.8f, "HOSPITAL spawns player INSIDE on floor (not on 3.0m roof)");

	// Reload Cemetery for sim tests
	CHECK(pg3d_assets_load_level(&s_assets, 0), "reload Cemetery");
	pg3d_sim_init(&s_game, &s_assets);
	s_game.local_players = 4;
	s_game.unlock_all_weapons = true;
	pg3d_sim_start_campaign(&s_game, 0);
	s_game.request_level_reload = false;
	s_game.loading_timer = 0.0f;
	PgPadState pads[4];
	memset(pads, 0, sizeof(pads));
	pg3d_sim_update(&s_game, pads, 1.0f / 30.0f);
	CHECK(s_game.scene == PG3D_SCENE_PLAYING, "transitions to PLAYING");
	CHECK(s_game.players[0].owned[13], "unlock_all grants all 14 weapons");

	for (int p = 0; p < 4; p++) {
		pads[p].connected = true;
		pads[p].move_y = (p & 1) ? -1.0f : 1.0f;
		pads[p].look_x = (p == 1) ? 0.5f : 0.0f;
	}
	PgVec3 sp[4]; for (int p = 0; p < 4; p++) sp[p] = s_game.players[p].pos;
	for (int t = 0; t < 20; t++) pg3d_sim_update(&s_game, pads, 1.0f / 30.0f);
	for (int p = 0; p < 4; p++) {
		const float dx = s_game.players[p].pos.x - sp[p].x, dz = s_game.players[p].pos.z - sp[p].z;
		CHECK(sqrtf(dx*dx + dz*dz) > 0.05f, "player moves independently");
	}
	memset(pads, 0, sizeof(pads));
	for (int t = 0; t < 30 * 10; t++) pg3d_sim_update(&s_game, pads, 1.0f / 30.0f);
	CHECK(s_game.live_zombies > 0 && s_game.live_zombies <= PG3D_MAX_ENEMIES_LIVE, "zombies spawn & cap at 25");

	s_game.dead_zombies = 50;
	pg3d_sim_update(&s_game, pads, 1.0f / 30.0f);
	CHECK(s_game.portal_active, "portal activates at 50 kills");

	// Verify CTF gamemode & toggleable player-like bots!
	s_game.mode = PG3D_MODE_CTF;
	s_game.bot_count = 6;
	pg3d_sim_start_campaign(&s_game, 0);
	s_game.request_level_reload = false;
	s_game.loading_timer = 0.0f;
	pg3d_sim_update(&s_game, pads, 1.0f / 30.0f);
	int active_bots = 0, ranged_bots = 0;
	int32_t first_wpn = -1, distinct_wpns = 0;
	PgVec3 bot_start[PG3D_MAX_BOTS];
	for (int b = 0; b < PG3D_MAX_BOTS; b++) {
		bot_start[b] = s_game.bots[b].pos;
		if (s_game.bots[b].active) {
			active_bots++;
			const int32_t wi = s_game.bots[b].weapon_idx;
			if (wi >= 0 && (uint32_t)wi < s_assets.weapon_count && !s_assets.weapons[wi].is_melee)
				ranged_bots++;
			if (first_wpn < 0) { first_wpn = wi; distinct_wpns = 1; }
			else if (wi != first_wpn) { distinct_wpns = 2; }
		}
	}
	CHECK(active_bots == 6, "CTF spawns 6 player-like bots");
	CHECK(ranged_bots == 6, "CTF bots equip real ranged weapons");
	CHECK(distinct_wpns >= 2, "CTF bots spawn with varied real weapons");
	CHECK(s_game.flags[0].state == PG3D_FLAG_AT_BASE && s_game.flags[1].state == PG3D_FLAG_AT_BASE, "CTF flags start at bases");
	for (int t = 0; t < 60; t++) pg3d_sim_update(&s_game, pads, 1.0f / 30.0f);
	CHECK(s_game.match_timer < (float)PG3D_MATCH_TIME_SEC, "CTF match timer ticks down");
	int moved_bots = 0;
	for (int b = 0; b < PG3D_MAX_BOTS; b++) {
		if (!s_game.bots[b].active) continue;
		const float dx = s_game.bots[b].pos.x - bot_start[b].x;
		const float dz = s_game.bots[b].pos.z - bot_start[b].z;
		if (sqrtf(dx*dx + dz*dz) > 0.2f) moved_bots++;
	}
	CHECK(moved_bots >= 4, "CTF bots navigate map smoothly");

	// Verify crosshair-evasion detection on an enemy bot in clear line-of-sight
	{
		s_game.players[0].team = 0;
		s_game.players[0].alive = true;
		s_game.players[0].pos = pg_v3(0.0f, 1.0f, 0.0f);
		s_game.players[0].yaw = 0.0f; // LH +Z forward
		s_game.players[0].pitch = 0.0f;
		Pg3dBot *eb = &s_game.bots[0];
		eb->active = true;
		eb->alive = true;
		eb->team = 1;
		eb->pos = pg_v3(0.0f, 1.0f, 6.0f);
		eb->evading = false;
		pg3d_sim_update(&s_game, pads, 1.0f / 30.0f);
		CHECK(eb->evading, "bot detects player crosshair and triggers evasion");
	}

	// Verify bots=0 disables bots cleanly in DM
	s_game.mode = PG3D_MODE_DM;
	s_game.bot_count = 0;
	pg3d_sim_start_campaign(&s_game, 2); // City (all 20,521 collision tris!)
	CHECK(pg3d_assets_load_level(&s_assets, 2), "reload City with full collision");
	s_game.request_level_reload = false;
	s_game.loading_timer = 0.0f;
	pg3d_sim_update(&s_game, pads, 1.0f / 30.0f);
	active_bots = 0;
	for (int b = 0; b < PG3D_MAX_BOTS; b++) if (s_game.bots[b].active) active_bots++;
	CHECK(active_bots == 0, "DM respects BOTS OFF toggle");
	CHECK(s_assets.active_level.tri_col_count > 18000, "City includes full MeshCollider tris (>18k)");

	// Stress-test 8 bots on City for 10s (300 ticks): verify no permanent wall-pinning & strategy diversity
	s_game.mode = PG3D_MODE_CTF;
	s_game.bot_count = 8;
	pg3d_sim_start_campaign(&s_game, 2);
	s_game.request_level_reload = false;
	s_game.loading_timer = 0.0f;
	pg3d_sim_update(&s_game, pads, 1.0f / 30.0f);
	PgVec3 city_start[PG3D_MAX_BOTS];
	uint8_t strat_mask = 0;
	for (int b = 0; b < PG3D_MAX_BOTS; b++) {
		city_start[b] = s_game.bots[b].pos;
		if (s_game.bots[b].active) strat_mask |= (uint8_t)(1u << (s_game.bots[b].strategy & 3));
	}
	int distinct_strats = 0;
	for (int s = 0; s < 4; s++) if (strat_mask & (1u << s)) distinct_strats++;
	CHECK(distinct_strats >= 2, "bots spawn with diverse strategies (rusher/flanker/skirmisher/defender)");
	float max_travel = 0.0f;
	int unstuck_bots = 0;
	for (int t = 0; t < 300; t++) pg3d_sim_update(&s_game, pads, 1.0f / 30.0f);
	for (int b = 0; b < PG3D_MAX_BOTS; b++) {
		if (!s_game.bots[b].active) continue;
		const float dx = s_game.bots[b].pos.x - city_start[b].x;
		const float dz = s_game.bots[b].pos.z - city_start[b].z;
		const float dist = sqrtf(dx*dx + dz*dz);
		if (dist > max_travel) max_travel = dist;
		if (s_game.bots[b].stuck_count < 4) unstuck_bots++;
	}
	CHECK(max_travel > 5.0f, "City bots actively navigate across map");
	CHECK(unstuck_bots >= 6, "City bots escape obstacles instead of pinning into walls");

	// Verify Brazilian Portuguese & experimental Russian localization + UTF-8 glyph coverage
	{
		const Pg3dStrings *pt = pg3d_loc_get(PG3D_LANG_PT_BR);
		const Pg3dStrings *ru = pg3d_loc_get(PG3D_LANG_RU);
		CHECK(strcmp(pt->menu_play, "JOGAR CAMPANHA") == 0, "PT-BR menu string loaded");
		CHECK(strcmp(pg3d_loc_map_name(PG3D_LANG_PT_BR, "CEMETERY"), "CEMITÉRIO") == 0, "PT-BR map name translated");
		CHECK(strcmp(pg3d_loc_map_name(PG3D_LANG_RU, "HOSPITAL"), "БОЛЬНИЦА") == 0, "RU map name translated");
		CHECK(strcmp(pg3d_loc_weapon_name(PG3D_LANG_PT_BR, "SHOTGUN"), "ESCOPETA") == 0, "PT-BR weapon name translated");
		CHECK(pg3d_utf8_strlen(ru->lobby_title) > 5, "UTF-8 strlen decodes Russian Cyrillic");
		const char *sample = "ÁÀÂÃÇÉÊÍÓÔÕÚАБВГДЕЁЖЗИЙКЛМНОПРСТУФХЦЧШЩЪЫЬЭЮЯ";
		int non_empty = 0, total = 0;
		while (*sample) {
			uint8_t rows[10];
			pg3d_glyph_rows(pg3d_utf8_next(&sample), rows);
			int lit = 0; for (int r = 0; r < 10; r++) if (rows[r]) lit++;
			if (lit > 0) non_empty++;
			total++;
		}
		CHECK(non_empty == total && total == 45, "all 12 PT-BR accented + 33 Russian Cyrillic glyphs render");
	}

	pg3d_assets_free_all(&s_assets);
	printf("PG3D-2.7/2.8 v2 port tests: %d passed, %d failed\n", g_pass, g_fail);
	return g_fail == 0 ? 0 : 1;
}
