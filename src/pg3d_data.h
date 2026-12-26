#ifndef PG3D_DATA_H
#define PG3D_DATA_H

#include <stdbool.h>
#include <stdint.h>

#include "engine/core/pg_types.h"

enum {
	PG3D_MAX_LEVELS = 16,
	PG3D_CAMPAIGN_LEVELS = 7,
	PG3D_MAX_WEAPONS = 16,
	PG3D_MAX_ENEMY_TYPES = 7,
	PG3D_MAX_SKINS = 40,
	PG3D_MAX_AUDIO = 48,
	PG3D_MAX_UI_TEX = 48,
	PG3D_MAX_ZONES = 32,
	PG3D_MAX_PARTS = 12,
	PG3D_MAX_CLIPS = 3,
	PG3D_MAX_LIGHTMAPS = 8,
};

typedef struct {
	float x, y, z;
	float r, g, b, a;
	float u, v;
} Pg3dVertex; // 36 bytes (weapons, enemies, player rig, UI, dynamic)

typedef struct {
	float x, y, z;
	float r, g, b, a;
	float u, v;
	float u2, v2;
} Pg3dLevelVertex; // 44 bytes (PGL2 lightmapped static level geometry)

typedef struct {
	uint32_t width;
	uint32_t height;
	uint32_t *argb; // Big-endian 0xAARRGGBB on PPC, native 0xAARRGGBB on CPU
} Pg3dTextureData;

typedef struct {
	uint32_t tex_idx;
	uint32_t vert_count;
	uint32_t index_count;
	Pg3dVertex *verts;
	uint16_t *indices;
} Pg3dBatch;

typedef struct {
	uint32_t tex_idx;
	int32_t lm_idx; // -1 unlightmapped, 0..N index into active_level.lightmaps[]
	uint32_t vert_count;
	uint32_t index_count;
	Pg3dLevelVertex *verts;
	uint16_t *indices;
} Pg3dLevelBatch;

typedef struct {
	float t, x, y, z;
} Pg3dPosKey;

typedef struct {
	float t, x, y, z, w;
} Pg3dRotKey;

typedef struct {
	uint32_t part_idx;
	uint32_t pos_count;
	uint32_t rot_count;
	Pg3dPosKey *pos_keys;
	Pg3dRotKey *rot_keys;
} Pg3dAnimTrack;

typedef struct {
	float duration;
	uint32_t track_count;
	Pg3dAnimTrack *tracks;
} Pg3dAnimClip;

typedef struct {
	char name[32];
	int32_t parent;
	float pos[3];
	float rot[4];   // x, y, z, w quaternion
	float scale[3];
	uint32_t batch_count;
	Pg3dBatch *batches;
} Pg3dPart;

typedef struct {
	uint32_t tex_count;
	Pg3dTextureData *textures;
	float root_off[3]; // Centers XZ on (0,0) and grounds min_y to 0.0!
	uint32_t part_count;
	Pg3dPart *parts;
	uint32_t clip_count;
	Pg3dAnimClip clips[PG3D_MAX_CLIPS]; // 0=walk, 1=attack, 2=dead
} Pg3dRig;

typedef struct {
	char name[32];
	int16_t *pcm;
	uint32_t samples;
	uint32_t rate;
} Pg3dAudioClip;

typedef struct {
	char key[32];
	Pg3dTextureData tex;
} Pg3dUiTex;

typedef struct {
	char name[32];
	char tag[32];
	int32_t is_serial;
	int32_t is_melee;
	int32_t initial_ammo;
	int32_t clip_size;
	int32_t max_ammo;
	int32_t damage;
	int32_t probability;
	int32_t sfx_shoot;
	int32_t sfx_reload;
	int32_t sfx_empty;
	float range;
	float speed_mod;
	float dmg_range_min;
	float dmg_range_max;
	PgVec3 gun_pos;
	float shoot_len;
	float reload_len;

	uint32_t shoot_key_count;
	uint32_t reload_key_count;
	Pg3dPosKey *shoot_keys;
	Pg3dPosKey *reload_keys;

	uint32_t tex_count;
	Pg3dTextureData *textures;
	uint32_t batch_count;
	Pg3dBatch *batches;
} Pg3dWeaponDef;

typedef struct {
	char model_name[32];
	char prefab_name[32];
	float health;
	float walk_speed;
	float attack_speed;
	float attack_dist;
	float time_to_hit;
	float detect_radius;
	float height;
	int32_t damage;
	int32_t score_per_kill;
	int32_t sfx_hurt;
	int32_t sfx_voice;
	int32_t sfx_bite;
	int32_t sfx_death;

	Pg3dRig rig;
} Pg3dEnemyDef;

typedef struct {
	char name[32];
	int32_t level_num;
	Pg3dTextureData tex;
} Pg3dEnemySkin;

typedef struct {
	float x, y, z, w, d;
} Pg3dZone;

typedef struct {
	float min_x, min_y, min_z;
	float max_x, max_y, max_z;
} Pg3dAabb;

typedef struct {
	PgVec3 a, b, c;
} Pg3dTri;

typedef struct {
	bool loaded;
	char name[32];
	int32_t skin_level;
	int32_t music_id;
	bool portal_valid;
	bool fog_enabled;
	PgVec3 player_spawn;
	float player_yaw;
	PgVec3 portal_pos;
	float fog_color[3];
	float ambient[3];
	float fog_start;
	float fog_end;
	float min_y;
	float max_y;
	int32_t zombie_types[3];
	Pg3dAabb bounds;

	uint32_t enemy_zone_count;
	Pg3dZone *enemy_zones;
	uint32_t bonus_zone_count;
	Pg3dZone *bonus_zones;
	uint32_t box_col_count;
	Pg3dAabb *box_cols;
	uint32_t tri_col_count;
	Pg3dTri *tri_cols;

	uint32_t lm_count;
	Pg3dTextureData *lightmaps;

	uint32_t tex_count;
	Pg3dTextureData *textures;
	uint32_t batch_count;
	Pg3dLevelBatch *batches;
} Pg3dLevel;

typedef struct {
	char name[32];
	int32_t index;
	int32_t skin_level;
	int32_t music_id;
} Pg3dLevelInfo;

typedef struct {
	char base_dir[64];
	int32_t level_count;
	Pg3dLevelInfo levels[PG3D_MAX_LEVELS];

	uint32_t audio_count;
	Pg3dAudioClip audio[PG3D_MAX_AUDIO];

	uint32_t ui_count;
	Pg3dUiTex ui[PG3D_MAX_UI_TEX];

	uint32_t weapon_count;
	Pg3dWeaponDef weapons[PG3D_MAX_WEAPONS];

	uint32_t enemy_count;
	Pg3dEnemyDef enemies[PG3D_MAX_ENEMY_TYPES];
	uint32_t skin_count;
	Pg3dEnemySkin skins[PG3D_MAX_SKINS];
	Pg3dRig player_rig; // Real articulated PG3D-2.7 player character model!

	Pg3dLevel active_level;
} Pg3dAssets;

bool pg3d_assets_load_core(Pg3dAssets *a, const char *base_dir);
bool pg3d_assets_load_level(Pg3dAssets *a, int32_t level_idx);
void pg3d_assets_free_level(Pg3dLevel *lv);
void pg3d_assets_free_all(Pg3dAssets *a);

int32_t pg3d_ui_find(const Pg3dAssets *a, const char *key);
int32_t pg3d_enemy_skin_find(const Pg3dAssets *a, const char *model_name, int32_t skin_level);

#endif
