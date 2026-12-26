#ifndef PG_TYPES_H
#define PG_TYPES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Shared game-wide compile-time limits (sized for 512 MB Xbox 360 unified memory with zero hot-path malloc).
enum {
	PG_MAX_LOCAL_PLAYERS = 4,
	PG_MAX_FIGHTERS = 8,
	PG_MAX_WEAPONS = 4,
	PG_MAX_SPAWNS = 16,
	PG_MAX_PICKUPS = 12,
	PG_MAX_JUMPPADS = 6,
	PG_MAX_PARTICLES = 192,
	PG_MAX_TRACERS = 24,
	PG_MAX_KILLFEED = 5,
	PG_MAX_WAYPOINTS = 24,

	PG_MAP_SIZE_X = 36,
	PG_MAP_SIZE_Y = 16,
	PG_MAP_SIZE_Z = 36,

	PG_NAME_LEN = 16,
};

// Keep 32-bit colors outside enums of sizes (xsdk PITFALLS.md: signed promotion bug with GCC).
static const uint32_t PG_COL_SKY_CLEAR = 0xFF56B4FFu;
static const uint32_t PG_COL_MENU_BG   = 0xFF1A2A3Au;

typedef struct {
	float x;
	float y;
	float z;
} PgVec3;

typedef struct {
	float m[16]; // Column-major 4x4 matrix
} PgMat4;

typedef struct {
	int32_t x;
	int32_t y;
	int32_t w;
	int32_t h;
} PgRect;

typedef struct {
	float x;
	float y;
	float z;
	float r;
	float g;
	float b;
	float a;
	float u;
	float v;
} PgWorldVertex; // 36 bytes (9 floats, 4-byte aligned for Xenos)

typedef struct {
	float x;
	float y;
	float z;
	float r;
	float g;
	float b;
	float a;
} PgHudVertex; // 28 bytes (7 floats, 4-byte aligned for Xenos)

typedef struct {
	uint32_t x;
	uint32_t y;
	uint32_t w;
	uint32_t h;
} PgViewport;

typedef enum {
	PG_SCENE_TITLE = 0,
	PG_SCENE_LOBBY,
	PG_SCENE_CONTROLS,
	PG_SCENE_MATCH,
	PG_SCENE_PAUSED,
	PG_SCENE_RESULTS,
} PgScene;

typedef enum {
	PG_SFX_NONE = 0,
	PG_SFX_RIFLE,
	PG_SFX_PISTOL,
	PG_SFX_MELEE,
	PG_SFX_SNIPER,
	PG_SFX_RELOAD,
	PG_SFX_EMPTY,
	PG_SFX_IMPACT,
	PG_SFX_HITMARKER,
	PG_SFX_HEADSHOT,
	PG_SFX_KILL,
	PG_SFX_HURT,
	PG_SFX_JUMP,
	PG_SFX_JUMPPAD,
	PG_SFX_STEP_STONE,
	PG_SFX_STEP_WATER,
	PG_SFX_PICKUP,
	PG_SFX_UI_MOVE,
	PG_SFX_UI_SELECT,
	PG_SFX_UI_BACK,
	PG_SFX_MATCH_START,
	PG_SFX_MATCH_END,
	PG_SFX_COUNT,
} PgSfxId;

#endif
