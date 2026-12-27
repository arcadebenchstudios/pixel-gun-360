#ifndef PG3D_SIM_H
#define PG3D_SIM_H

#include <stdbool.h>
#include <stdint.h>

#include "engine/core/pg_types.h"
#include "engine/input/pg_input.h"
#include "src/pg3d_data.h"
#include "src/pg3d_loc.h"

enum {
	PG3D_MAX_ENEMIES_LIVE = 25,
	PG3D_MAX_BONUSES = 10,
	PG3D_MAX_TRACERS = 16,
	PG3D_MAX_PLAYER_HEALTH = 9,
	PG3D_ZOMBIES_IN_WAVE = 4,
	PG3D_MAX_BOTS = 8,
	PG3D_CTF_WIN_SCORE = 3,
	PG3D_MATCH_TIME_SEC = 180,
};

typedef enum {
	PG3D_MODE_COOP = 0, // Classic PG3D 2.7 Co-op Campaign
	PG3D_MODE_DM   = 1, // Deathmatch (players + optional bots)
	PG3D_MODE_CTF  = 2, // Capture the Flag (Red vs Blue, players + optional bots)
} Pg3dMode;

typedef enum {
	PG3D_SCENE_MENU = 0,
	PG3D_SCENE_LOBBY,
	PG3D_SCENE_LOADING,
	PG3D_SCENE_PLAYING,
	PG3D_SCENE_PAUSED,
	PG3D_SCENE_GAMEOVER,
	PG3D_SCENE_RESULTS,
} Pg3dScene;

typedef enum {
	PG3D_BONUS_HEALTH = 0,
	PG3D_BONUS_AMMO = 1,
	PG3D_BONUS_WEAPON = 2,
} Pg3dBonusKind;

typedef enum {
	PG3D_FLAG_AT_BASE = 0,
	PG3D_FLAG_CARRIED = 1,
	PG3D_FLAG_DROPPED = 2,
} Pg3dFlagState;

typedef struct {
	Pg3dFlagState state;
	PgVec3 base_pos;
	PgVec3 pos;
	bool carrier_is_bot;
	int32_t carrier_idx;
	float return_timer;
} Pg3dFlag;

typedef struct {
	bool active;
	int32_t local_idx;
	int32_t pad_idx;
	int32_t team; // 0 = BLUE, 1 = RED
	char name[12];
	uint32_t color_argb;

	PgVec3 pos;
	PgVec3 vel;
	float yaw;
	float pitch;
	bool grounded;
	float coyote_t;

	bool alive;
	int32_t health;
	int32_t max_health;
	float revive_timer;
	int32_t kills;
	int32_t deaths;

	bool owned[PG3D_MAX_WEAPONS];
	int32_t clip[PG3D_MAX_WEAPONS];
	int32_t backpack[PG3D_MAX_WEAPONS];
	int32_t cur_weapon;

	float shoot_timer;
	float reload_timer;
	float gun_flash_timer;
	float hurt_flash;
	float walk_phase;
	float melee_pending_timer;
	int32_t melee_target_enemy;
	int32_t melee_target_player;
} Pg3dPlayer;

typedef struct {
	bool active;
	bool alive;
	int32_t team; // 0 = BLUE, 1 = RED
	char name[12];
	uint32_t color_argb;
	PgVec3 pos;
	float yaw;
	float walk_phase;
	int32_t health;
	int32_t max_health;
	float respawn_timer;
	int32_t weapon_idx;
	float fire_cd;
	float hurt_flash;
	int32_t kills;
	int32_t deaths;
	PgVec3 patrol_dir;
	float patrol_timer;
	float ground_y;
	// Human-like tactical AI state
	PgVec3 vel;
	bool grounded;
	PgVec3 waypoint;
	bool has_waypoint;
	PgVec3 last_pos;
	float stuck_timer;
	int32_t stuck_count;
	float strafe_dir;     // -1 left, +1 right
	float strafe_timer;
	float dodge_cd;
	float burst_timer;
	float swing_timer;
	int32_t ammo_left;
	float reload_timer;
	bool evading;         // true when dodging player's crosshair
	// Randomized strategy, flanking & committed obstacle detour
	uint8_t strategy;     // 0=rusher, 1=flanker, 2=skirmisher, 3=defender
	float speed_scale;
	float flank_side;     // -1 or +1 preferred side for flanks & wall-following
	float strategy_timer;
	float avoid_yaw;
	float avoid_timer;
	PgVec3 detour_pos;
	float detour_timer;
	float wander_yaw;
	float wander_timer;
} Pg3dBot;

typedef struct {
	bool active;
	bool alive;
	bool falling;
	int32_t type_idx;
	int32_t skin_idx;
	PgVec3 pos;
	float yaw;
	float health;
	float max_health;
	float speed;
	float hit_flash;
	float hit_cd;
	float death_timer;
	int32_t target_player;
	bool aggro;
	float walk_phase;
	PgVec3 patrol_dir;
	float patrol_timer;
	float last_gx, last_gz; // cached ground probe XZ for fast campaign FPS!
} Pg3dEnemy;

typedef struct {
	bool active;
	Pg3dBonusKind kind;
	int32_t weapon_idx;
	PgVec3 pos;
	float spin;
} Pg3dBonus;

typedef struct {
	bool active;
	PgVec3 a, b;
	float timer;
} Pg3dTracer;

typedef struct {
	Pg3dAssets *assets;
	Pg3dScene scene;

	// Exact GlobalGameController.cs state
	int32_t current_level;
	int32_t all_levels_completed;
	int32_t score;
	int32_t best_score;

	// Exact ZombieCreator.cs state
	int32_t live_zombies;
	int32_t dead_zombies;
	int32_t dead_since_fast;
	float spawn_interval;
	float spawn_timer;
	bool portal_active;

	// BonusCreator.cs state
	float bonus_timer;
	float weapon_bonus_timer;
	int32_t last_bonus_weapon;

	// Mode, CTF & Bot state
	Pg3dMode mode;
	bool pvp_mode; // synced with (mode != PG3D_MODE_COOP)
	int32_t bot_count; // 0, 4, 6, or 8 (toggleable in Lobby for DM & CTF!)
	int32_t team_score[2]; // [0]=BLUE captures/kills, [1]=RED captures/kills
	int32_t winner_team;   // -1 draw, 0 blue, 1 red, or player index in DM
	float match_timer;
	Pg3dFlag flags[2];     // [0]=BLUE flag, [1]=RED flag
	char event_banner[48];
	float event_timer;

	// Split-screen & menu state
	int32_t local_players;
	bool unlock_all_weapons;
	bool pad_connected[PG_MAX_LOCAL_PLAYERS];
	bool invert_y[PG_MAX_LOCAL_PLAYERS];
	float sensitivity;
	Pg3dLang lang;
	int32_t menu_cursor;
	int32_t lobby_cursor;
	int32_t pause_cursor;
	int32_t paused_by;
	float loading_timer;
	bool request_level_reload;
	bool request_quit;

	// Entities
	Pg3dPlayer players[PG_MAX_LOCAL_PLAYERS];
	Pg3dBot bots[PG3D_MAX_BOTS];
	Pg3dEnemy enemies[PG3D_MAX_ENEMIES_LIVE];
	Pg3dBonus bonuses[PG3D_MAX_BONUSES];
	Pg3dTracer tracers[PG3D_MAX_TRACERS];

	// Cached SFX clip IDs
	int32_t sfx_menu_music;
	int32_t sfx_ammo_bonus;
	int32_t sfx_life_bonus;
	int32_t sfx_change_weapon;

	uint32_t rng;
	float sim_time;
	float menu_cam_angle;
} Pg3dGame;

int32_t pg3d_enemies_to_kill(const Pg3dGame *g);
void pg3d_sim_init(Pg3dGame *g, Pg3dAssets *assets);
void pg3d_sim_enter_level(Pg3dGame *g, int32_t level_idx, bool preserve_health);
void pg3d_sim_start_campaign(Pg3dGame *g, int32_t start_level);
void pg3d_sim_update(Pg3dGame *g, const PgPadState pads[PG_MAX_LOCAL_PLAYERS], float dt);
void pg3d_sim_shoot(Pg3dGame *g, int32_t p_idx);

#endif
