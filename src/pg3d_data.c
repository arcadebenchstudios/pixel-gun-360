#include "src/pg3d_data.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "engine/filesystem/pg_io.h"

static bool rd_exact(FILE *fp, void *dst, size_t n)
{
	return n == 0 || fread(dst, 1, n, fp) == n;
}

static bool rd_u32_be(FILE *fp, uint32_t *out)
{
	uint8_t b[4];
	if (!rd_exact(fp, b, 4)) return false;
	*out = ((uint32_t)b[0] << 24) | ((uint32_t)b[1] << 16) | ((uint32_t)b[2] << 8) | b[3];
	return true;
}

static bool rd_i32_be(FILE *fp, int32_t *out)
{
	uint32_t u = 0;
	if (!rd_u32_be(fp, &u)) return false;
	*out = (int32_t)u;
	return true;
}

static bool rd_f32_be(FILE *fp, float *out)
{
	uint32_t u = 0;
	if (!rd_u32_be(fp, &u)) return false;
	memcpy(out, &u, 4);
	return true;
}

static bool rd_u16_array_be(FILE *fp, uint16_t *dst, uint32_t count)
{
	if (count == 0) return true;
	const size_t bytes = (size_t)count * 2u;
	uint8_t *raw = (uint8_t *)malloc(bytes);
	if (!raw) return false;
	const bool ok = rd_exact(fp, raw, bytes);
	if (ok) {
		for (uint32_t i = 0; i < count; i++)
			dst[i] = (uint16_t)(((uint16_t)raw[i * 2] << 8) | raw[i * 2 + 1]);
	}
	free(raw);
	return ok;
}

static bool rd_f32_array_be(FILE *fp, float *dst, uint32_t count)
{
	if (count == 0) return true;
	const size_t bytes = (size_t)count * 4u;
	uint8_t *raw = (uint8_t *)malloc(bytes);
	if (!raw) return false;
	const bool ok = rd_exact(fp, raw, bytes);
	if (ok) {
		for (uint32_t i = 0; i < count; i++) {
			const uint32_t u = ((uint32_t)raw[i * 4] << 24) | ((uint32_t)raw[i * 4 + 1] << 16)
				| ((uint32_t)raw[i * 4 + 2] << 8) | raw[i * 4 + 3];
			memcpy(&dst[i], &u, 4);
		}
	}
	free(raw);
	return ok;
}

static bool rd_argb_pixels(FILE *fp, uint32_t *dst, uint32_t bytes)
{
	if (bytes == 0) return true;
	const uint32_t n = bytes / 4u;
	uint8_t *raw = (uint8_t *)malloc(bytes);
	if (!raw) return false;
	const bool ok = rd_exact(fp, raw, bytes);
	if (ok) {
		for (uint32_t i = 0; i < n; i++) {
			dst[i] = ((uint32_t)raw[i * 4] << 24) | ((uint32_t)raw[i * 4 + 1] << 16)
				| ((uint32_t)raw[i * 4 + 2] << 8) | raw[i * 4 + 3];
		}
	}
	free(raw);
	return ok;
}

static FILE *open_pack(const char *base_dir, const char *name)
{
	char path[160];
#ifdef __XSDK__
	snprintf(path, sizeof(path), "%s\\%s", base_dir, name);
#else
	snprintf(path, sizeof(path), "%s/%s", base_dir, name);
#endif
	FILE *fp = fopen(path, "rb");
	if (!fp) pg_log("data: FAILED to open %s", path);
	return fp;
}

static bool load_tex_list(FILE *fp, uint32_t *out_count, Pg3dTextureData **out_arr)
{
	uint32_t count = 0;
	if (!rd_u32_be(fp, &count)) return false;
	uint32_t *offs = count ? (uint32_t *)malloc(count * sizeof(uint32_t)) : NULL;
	Pg3dTextureData *arr = count ? (Pg3dTextureData *)calloc(count, sizeof(Pg3dTextureData)) : NULL;
	for (uint32_t i = 0; i < count; i++) {
		if (!rd_u32_be(fp, &offs[i]) || !rd_u32_be(fp, &arr[i].width) || !rd_u32_be(fp, &arr[i].height)) {
			free(offs); free(arr); return false;
		}
	}
	uint32_t blob_bytes = 0;
	if (!rd_u32_be(fp, &blob_bytes)) { free(offs); free(arr); return false; }
	uint8_t *blob = blob_bytes ? (uint8_t *)malloc(blob_bytes) : NULL;
	if (blob_bytes && (!blob || !rd_exact(fp, blob, blob_bytes))) {
		free(blob); free(offs); free(arr); return false;
	}
	for (uint32_t i = 0; i < count; i++) {
		const uint32_t px_n = arr[i].width * arr[i].height;
		arr[i].argb = (uint32_t *)malloc((size_t)px_n * 4u);
		const uint8_t *src = blob + offs[i];
		for (uint32_t k = 0; k < px_n; k++) {
			arr[i].argb[k] = ((uint32_t)src[k * 4] << 24) | ((uint32_t)src[k * 4 + 1] << 16)
				| ((uint32_t)src[k * 4 + 2] << 8) | src[k * 4 + 3];
		}
	}
	free(blob); free(offs);
	*out_count = count;
	*out_arr = arr;
	return true;
}

static void free_tex_list(uint32_t count, Pg3dTextureData *arr)
{
	if (!arr) return;
	for (uint32_t i = 0; i < count; i++) free(arr[i].argb);
	free(arr);
}

static bool load_batches(FILE *fp, uint32_t *out_count, Pg3dBatch **out_arr)
{
	uint32_t count = 0;
	if (!rd_u32_be(fp, &count)) return false;
	Pg3dBatch *arr = count ? (Pg3dBatch *)calloc(count, sizeof(Pg3dBatch)) : NULL;
	for (uint32_t i = 0; i < count; i++) {
		if (!rd_u32_be(fp, &arr[i].tex_idx) || !rd_u32_be(fp, &arr[i].vert_count) || !rd_u32_be(fp, &arr[i].index_count)) {
			free(arr); return false;
		}
		arr[i].verts = arr[i].vert_count ? (Pg3dVertex *)malloc(arr[i].vert_count * sizeof(Pg3dVertex)) : NULL;
		arr[i].indices = arr[i].index_count ? (uint16_t *)malloc(arr[i].index_count * sizeof(uint16_t)) : NULL;
		if (!rd_f32_array_be(fp, (float *)arr[i].verts, arr[i].vert_count * 9u)
			|| !rd_u16_array_be(fp, arr[i].indices, arr[i].index_count)) {
			free(arr); return false;
		}
	}
	*out_count = count;
	*out_arr = arr;
	return true;
}

static void free_batches(uint32_t count, Pg3dBatch *arr)
{
	if (!arr) return;
	for (uint32_t i = 0; i < count; i++) {
		free(arr[i].verts);
		free(arr[i].indices);
	}
	free(arr);
}

static bool load_level_batches(FILE *fp, uint32_t *out_count, Pg3dLevelBatch **out_arr)
{
	uint32_t count = 0;
	if (!rd_u32_be(fp, &count)) return false;
	Pg3dLevelBatch *arr = count ? (Pg3dLevelBatch *)calloc(count, sizeof(Pg3dLevelBatch)) : NULL;
	for (uint32_t i = 0; i < count; i++) {
		if (!rd_u32_be(fp, &arr[i].tex_idx) || !rd_i32_be(fp, &arr[i].lm_idx)
			|| !rd_u32_be(fp, &arr[i].vert_count) || !rd_u32_be(fp, &arr[i].index_count)) {
			free(arr); return false;
		}
		arr[i].verts = arr[i].vert_count ? (Pg3dLevelVertex *)malloc(arr[i].vert_count * sizeof(Pg3dLevelVertex)) : NULL;
		arr[i].indices = arr[i].index_count ? (uint16_t *)malloc(arr[i].index_count * sizeof(uint16_t)) : NULL;
		if (!rd_f32_array_be(fp, (float *)arr[i].verts, arr[i].vert_count * 11u)
			|| !rd_u16_array_be(fp, arr[i].indices, arr[i].index_count)) {
			free(arr); return false;
		}
	}
	*out_count = count;
	*out_arr = arr;
	return true;
}

static bool load_rig(FILE *fp, Pg3dRig *r)
{
	memset(r, 0, sizeof(*r));
	if (!load_tex_list(fp, &r->tex_count, &r->textures)) return false;
	if (!rd_f32_array_be(fp, r->root_off, 3) || !rd_u32_be(fp, &r->part_count)) return false;
	r->parts = r->part_count ? (Pg3dPart *)calloc(r->part_count, sizeof(Pg3dPart)) : NULL;
	for (uint32_t i = 0; i < r->part_count; i++) {
		Pg3dPart *pt = &r->parts[i];
		if (!rd_exact(fp, pt->name, 32) || !rd_i32_be(fp, &pt->parent)
			|| !rd_f32_array_be(fp, pt->pos, 3) || !rd_f32_array_be(fp, pt->rot, 4)
			|| !rd_f32_array_be(fp, pt->scale, 3)
			|| !load_batches(fp, &pt->batch_count, &pt->batches))
			return false;
	}
	if (!rd_u32_be(fp, &r->clip_count)) return false;
	for (uint32_t c = 0; c < r->clip_count; c++) {
		Pg3dAnimClip dummy = { 0 };
		Pg3dAnimClip *cl = (c < PG3D_MAX_CLIPS) ? &r->clips[c] : &dummy;
		if (!rd_f32_be(fp, &cl->duration) || !rd_u32_be(fp, &cl->track_count)) return false;
		cl->tracks = cl->track_count ? (Pg3dAnimTrack *)calloc(cl->track_count, sizeof(Pg3dAnimTrack)) : NULL;
		for (uint32_t t = 0; t < cl->track_count; t++) {
			Pg3dAnimTrack *tr = &cl->tracks[t];
			if (!rd_u32_be(fp, &tr->part_idx) || !rd_u32_be(fp, &tr->pos_count) || !rd_u32_be(fp, &tr->rot_count))
				return false;
			tr->pos_keys = tr->pos_count ? (Pg3dPosKey *)malloc(tr->pos_count * sizeof(Pg3dPosKey)) : NULL;
			tr->rot_keys = tr->rot_count ? (Pg3dRotKey *)malloc(tr->rot_count * sizeof(Pg3dRotKey)) : NULL;
			if (!rd_f32_array_be(fp, (float *)tr->pos_keys, tr->pos_count * 4u)
				|| !rd_f32_array_be(fp, (float *)tr->rot_keys, tr->rot_count * 5u))
				return false;
		}
		if (c >= PG3D_MAX_CLIPS && cl->tracks) {
			for (uint32_t t = 0; t < cl->track_count; t++) { free(cl->tracks[t].pos_keys); free(cl->tracks[t].rot_keys); }
			free(cl->tracks);
		}
	}
	return true;
}

static void free_rig(Pg3dRig *r)
{
	free_tex_list(r->tex_count, r->textures);
	for (uint32_t i = 0; i < r->part_count; i++)
		free_batches(r->parts[i].batch_count, r->parts[i].batches);
	free(r->parts);
	for (uint32_t c = 0; c < r->clip_count && c < PG3D_MAX_CLIPS; c++) {
		for (uint32_t t = 0; t < r->clips[c].track_count; t++) {
			free(r->clips[c].tracks[t].pos_keys);
			free(r->clips[c].tracks[t].rot_keys);
		}
		free(r->clips[c].tracks);
	}
	memset(r, 0, sizeof(*r));
}

static bool load_manifest(Pg3dAssets *a)
{
	FILE *fp = open_pack(a->base_dir, "manifest.bin");
	if (!fp) return false;
	char magic[4];
	uint32_t lc = 0, wc = 0, ec = 0;
	if (!rd_exact(fp, magic, 4) || memcmp(magic, "PGMF", 4) != 0
		|| !rd_u32_be(fp, &lc) || !rd_u32_be(fp, &wc) || !rd_u32_be(fp, &ec)) {
		fclose(fp); return false;
	}
	if (lc > PG3D_MAX_LEVELS) lc = PG3D_MAX_LEVELS;
	a->level_count = (int32_t)lc;
	for (uint32_t i = 0; i < lc; i++) {
		rd_exact(fp, a->levels[i].name, 32);
		a->levels[i].name[31] = '\0';
		rd_i32_be(fp, &a->levels[i].index);
		rd_i32_be(fp, &a->levels[i].skin_level);
		rd_i32_be(fp, &a->levels[i].music_id);
	}
	fclose(fp);
	return true;
}

static bool load_audio(Pg3dAssets *a)
{
	FILE *fp = open_pack(a->base_dir, "audio.bin");
	if (!fp) return false;
	char magic[4];
	uint32_t count = 0;
	if (!rd_exact(fp, magic, 4) || memcmp(magic, "PGAU", 4) != 0 || !rd_u32_be(fp, &count)) {
		fclose(fp); return false;
	}
	if (count > PG3D_MAX_AUDIO) count = PG3D_MAX_AUDIO;
	uint32_t offs[PG3D_MAX_AUDIO];
	for (uint32_t i = 0; i < count; i++) {
		Pg3dAudioClip *c = &a->audio[i];
		if (!rd_exact(fp, c->name, 32) || !rd_u32_be(fp, &offs[i])
			|| !rd_u32_be(fp, &c->samples) || !rd_u32_be(fp, &c->rate)) {
			fclose(fp); return false;
		}
		c->name[31] = '\0';
	}
	const long blob_start = ftell(fp);
	fseek(fp, 0, SEEK_END);
	const long total_sz = ftell(fp);
	const size_t blob_bytes = (total_sz > blob_start) ? (size_t)(total_sz - blob_start) : 0;
	fseek(fp, blob_start, SEEK_SET);
	uint8_t *blob = blob_bytes ? (uint8_t *)malloc(blob_bytes) : NULL;
	if (blob_bytes && (!blob || !rd_exact(fp, blob, blob_bytes))) { free(blob); fclose(fp); return false; }
	for (uint32_t i = 0; i < count; i++) {
		Pg3dAudioClip *c = &a->audio[i];
		if (c->samples == 0 || (size_t)offs[i] + (size_t)c->samples * 2u > blob_bytes) { c->pcm = NULL; continue; }
		c->pcm = (int16_t *)malloc((size_t)c->samples * sizeof(int16_t));
		const uint8_t *src = blob + offs[i];
		for (uint32_t k = 0; k < c->samples; k++)
			c->pcm[k] = (int16_t)(((uint16_t)src[k * 2] << 8) | src[k * 2 + 1]);
	}
	free(blob);
	a->audio_count = count;
	fclose(fp);
	pg_log("data: loaded %u original audio clips", (unsigned)count);
	return true;
}

static bool load_ui(Pg3dAssets *a)
{
	FILE *fp = open_pack(a->base_dir, "ui.bin");
	if (!fp) return false;
	char magic[4];
	uint32_t count = 0;
	if (!rd_exact(fp, magic, 4) || memcmp(magic, "PGUI", 4) != 0 || !rd_u32_be(fp, &count)) {
		fclose(fp); return false;
	}
	if (count > PG3D_MAX_UI_TEX) count = PG3D_MAX_UI_TEX;
	for (uint32_t i = 0; i < count; i++) {
		Pg3dUiTex *u = &a->ui[i];
		uint32_t bytes = 0;
		if (!rd_exact(fp, u->key, 32) || !rd_u32_be(fp, &u->tex.width)
			|| !rd_u32_be(fp, &u->tex.height) || !rd_u32_be(fp, &bytes)) {
			fclose(fp); return false;
		}
		u->key[31] = '\0';
		u->tex.argb = bytes ? (uint32_t *)malloc(bytes) : NULL;
		if (!rd_argb_pixels(fp, u->tex.argb, bytes)) { fclose(fp); return false; }
	}
	a->ui_count = count;
	fclose(fp);
	pg_log("data: loaded %u UI textures", (unsigned)count);
	return true;
}

static bool load_weapons(Pg3dAssets *a)
{
	FILE *fp = open_pack(a->base_dir, "weapons.bin");
	if (!fp) return false;
	char magic[4];
	uint32_t count = 0;
	if (!rd_exact(fp, magic, 4) || memcmp(magic, "PGW2", 4) != 0 || !rd_u32_be(fp, &count)) {
		fclose(fp); return false;
	}
	if (count > PG3D_MAX_WEAPONS) count = PG3D_MAX_WEAPONS;
	for (uint32_t i = 0; i < count; i++) {
		Pg3dWeaponDef *w = &a->weapons[i];
		bool ok = rd_exact(fp, w->name, 32) && rd_exact(fp, w->tag, 32)
			&& rd_i32_be(fp, &w->is_serial) && rd_i32_be(fp, &w->is_melee)
			&& rd_i32_be(fp, &w->initial_ammo) && rd_i32_be(fp, &w->clip_size)
			&& rd_i32_be(fp, &w->max_ammo) && rd_i32_be(fp, &w->damage)
			&& rd_i32_be(fp, &w->probability) && rd_i32_be(fp, &w->sfx_shoot)
			&& rd_i32_be(fp, &w->sfx_reload) && rd_i32_be(fp, &w->sfx_empty)
			&& rd_f32_be(fp, &w->range) && rd_f32_be(fp, &w->speed_mod)
			&& rd_f32_be(fp, &w->dmg_range_min) && rd_f32_be(fp, &w->dmg_range_max)
			&& rd_f32_be(fp, &w->gun_pos.x) && rd_f32_be(fp, &w->gun_pos.y) && rd_f32_be(fp, &w->gun_pos.z)
			&& rd_f32_be(fp, &w->shoot_len) && rd_f32_be(fp, &w->reload_len)
			&& rd_u32_be(fp, &w->shoot_key_count) && rd_u32_be(fp, &w->reload_key_count);
		if (!ok) { fclose(fp); return false; }
		w->name[31] = '\0'; w->tag[31] = '\0';
		w->shoot_keys = w->shoot_key_count ? (Pg3dPosKey *)malloc(w->shoot_key_count * sizeof(Pg3dPosKey)) : NULL;
		w->reload_keys = w->reload_key_count ? (Pg3dPosKey *)malloc(w->reload_key_count * sizeof(Pg3dPosKey)) : NULL;
		if (!rd_f32_array_be(fp, (float *)w->shoot_keys, w->shoot_key_count * 4u)
			|| !rd_f32_array_be(fp, (float *)w->reload_keys, w->reload_key_count * 4u)
			|| !load_tex_list(fp, &w->tex_count, &w->textures)
			|| !load_batches(fp, &w->batch_count, &w->batches)) {
			fclose(fp); return false;
		}
	}
	a->weapon_count = count;
	fclose(fp);
	pg_log("data: loaded %u weapons (PGW2)", (unsigned)count);
	return true;
}

static bool load_enemies(Pg3dAssets *a)
{
	FILE *fp = open_pack(a->base_dir, "enemies.bin");
	if (!fp) return false;
	char magic[4];
	uint32_t ec = 0, sc = 0;
	if (!rd_exact(fp, magic, 4) || memcmp(magic, "PGE2", 4) != 0
		|| !rd_u32_be(fp, &ec) || !rd_u32_be(fp, &sc)) {
		fclose(fp); return false;
	}
	if (ec > PG3D_MAX_ENEMY_TYPES) ec = PG3D_MAX_ENEMY_TYPES;
	for (uint32_t i = 0; i < ec; i++) {
		Pg3dEnemyDef *e = &a->enemies[i];
		bool ok = rd_exact(fp, e->model_name, 32) && rd_exact(fp, e->prefab_name, 32)
			&& rd_f32_be(fp, &e->health) && rd_f32_be(fp, &e->walk_speed)
			&& rd_f32_be(fp, &e->attack_speed) && rd_f32_be(fp, &e->attack_dist)
			&& rd_f32_be(fp, &e->time_to_hit) && rd_f32_be(fp, &e->detect_radius)
			&& rd_f32_be(fp, &e->height) && rd_i32_be(fp, &e->damage)
			&& rd_i32_be(fp, &e->score_per_kill) && rd_i32_be(fp, &e->sfx_hurt)
			&& rd_i32_be(fp, &e->sfx_voice) && rd_i32_be(fp, &e->sfx_bite)
			&& rd_i32_be(fp, &e->sfx_death)
			&& load_rig(fp, &e->rig);
		if (!ok) { fclose(fp); return false; }
		e->model_name[31] = '\0'; e->prefab_name[31] = '\0';
	}
	a->enemy_count = ec;
	if (sc > PG3D_MAX_SKINS) sc = PG3D_MAX_SKINS;
	for (uint32_t i = 0; i < sc; i++) {
		Pg3dEnemySkin *sk = &a->skins[i];
		uint32_t bytes = 0;
		if (!rd_exact(fp, sk->name, 32) || !rd_i32_be(fp, &sk->level_num)
			|| !rd_u32_be(fp, &sk->tex.width) || !rd_u32_be(fp, &sk->tex.height)
			|| !rd_u32_be(fp, &bytes)) {
			fclose(fp); return false;
		}
		sk->name[31] = '\0';
		sk->tex.argb = bytes ? (uint32_t *)malloc(bytes) : NULL;
		if (!rd_argb_pixels(fp, sk->tex.argb, bytes)) { fclose(fp); return false; }
	}
	a->skin_count = sc;
	if (!load_rig(fp, &a->player_rig)) {
		pg_log("data: WARN could not load real player_rig");
		fclose(fp); return false;
	}
	fclose(fp);
	pg_log("data: loaded %u animated enemies + real player_rig (%u parts) + %u skins (PGE2)",
		(unsigned)ec, (unsigned)a->player_rig.part_count, (unsigned)sc);
	return true;
}

bool pg3d_assets_load_core(Pg3dAssets *a, const char *base_dir)
{
	memset(a, 0, sizeof(*a));
	snprintf(a->base_dir, sizeof(a->base_dir), "%s", base_dir);
	return load_manifest(a) && load_audio(a) && load_ui(a) && load_weapons(a) && load_enemies(a);
}

void pg3d_assets_free_level(Pg3dLevel *lv)
{
	free(lv->enemy_zones);
	free(lv->bonus_zones);
	free(lv->box_cols);
	free(lv->tri_cols);
	free_tex_list(lv->lm_count, lv->lightmaps);
	free_tex_list(lv->tex_count, lv->textures);
	if (lv->batches) {
		for (uint32_t i = 0; i < lv->batch_count; i++) {
			free(lv->batches[i].verts);
			free(lv->batches[i].indices);
		}
		free(lv->batches);
	}
	memset(lv, 0, sizeof(*lv));
}

bool pg3d_assets_load_level(Pg3dAssets *a, int32_t level_idx)
{
	pg3d_assets_free_level(&a->active_level);
	char fn[32];
	snprintf(fn, sizeof(fn), "level_%d.bin", (int)level_idx);
	FILE *fp = open_pack(a->base_dir, fn);
	if (!fp) return false;

	Pg3dLevel *lv = &a->active_level;
	char magic[4];
	int32_t pvalid = 0, fog = 0;
	bool ok = rd_exact(fp, magic, 4) && memcmp(magic, "PGL2", 4) == 0
		&& rd_exact(fp, lv->name, 32)
		&& rd_i32_be(fp, &lv->skin_level) && rd_i32_be(fp, &lv->music_id)
		&& rd_i32_be(fp, &pvalid) && rd_i32_be(fp, &fog)
		&& rd_u32_be(fp, &lv->enemy_zone_count)
		&& rd_f32_be(fp, &lv->player_spawn.x) && rd_f32_be(fp, &lv->player_spawn.y) && rd_f32_be(fp, &lv->player_spawn.z)
		&& rd_f32_be(fp, &lv->player_yaw)
		&& rd_f32_be(fp, &lv->portal_pos.x) && rd_f32_be(fp, &lv->portal_pos.y) && rd_f32_be(fp, &lv->portal_pos.z)
		&& rd_f32_array_be(fp, lv->fog_color, 3) && rd_f32_array_be(fp, lv->ambient, 3)
		&& rd_f32_be(fp, &lv->fog_start) && rd_f32_be(fp, &lv->fog_end)
		&& rd_f32_be(fp, &lv->min_y) && rd_f32_be(fp, &lv->max_y)
		&& rd_i32_be(fp, &lv->zombie_types[0]) && rd_i32_be(fp, &lv->zombie_types[1]) && rd_i32_be(fp, &lv->zombie_types[2])
		&& rd_f32_array_be(fp, &lv->bounds.min_x, 6);
	if (!ok) { fclose(fp); pg3d_assets_free_level(lv); return false; }
	lv->name[31] = '\0';
	lv->portal_valid = (pvalid != 0);
	lv->fog_enabled = (fog != 0);

	lv->enemy_zones = lv->enemy_zone_count ? (Pg3dZone *)malloc(lv->enemy_zone_count * sizeof(Pg3dZone)) : NULL;
	ok = rd_f32_array_be(fp, (float *)lv->enemy_zones, lv->enemy_zone_count * 5u)
		&& rd_u32_be(fp, &lv->bonus_zone_count);
	lv->bonus_zones = (ok && lv->bonus_zone_count) ? (Pg3dZone *)malloc(lv->bonus_zone_count * sizeof(Pg3dZone)) : NULL;
	ok = ok && rd_f32_array_be(fp, (float *)lv->bonus_zones, lv->bonus_zone_count * 5u)
		&& rd_u32_be(fp, &lv->box_col_count);
	lv->box_cols = (ok && lv->box_col_count) ? (Pg3dAabb *)malloc(lv->box_col_count * sizeof(Pg3dAabb)) : NULL;
	ok = ok && rd_f32_array_be(fp, (float *)lv->box_cols, lv->box_col_count * 6u)
		&& rd_u32_be(fp, &lv->tri_col_count);
	lv->tri_cols = (ok && lv->tri_col_count) ? (Pg3dTri *)malloc(lv->tri_col_count * sizeof(Pg3dTri)) : NULL;
	ok = ok && rd_f32_array_be(fp, (float *)lv->tri_cols, lv->tri_col_count * 9u)
		&& load_tex_list(fp, &lv->lm_count, &lv->lightmaps)
		&& load_tex_list(fp, &lv->tex_count, &lv->textures)
		&& load_level_batches(fp, &lv->batch_count, &lv->batches);
	fclose(fp);
	if (!ok) { pg3d_assets_free_level(lv); return false; }

	lv->loaded = true;
	pg_log("data: loaded level_%d '%s' (%u tex, %u lm, %u batches, %u boxCol, %u triCol, %u zones)",
		(int)level_idx, lv->name, (unsigned)lv->tex_count, (unsigned)lv->lm_count, (unsigned)lv->batch_count,
		(unsigned)lv->box_col_count, (unsigned)lv->tri_col_count, (unsigned)lv->enemy_zone_count);
	return true;
}

void pg3d_assets_free_all(Pg3dAssets *a)
{
	pg3d_assets_free_level(&a->active_level);
	for (uint32_t i = 0; i < a->audio_count; i++) free(a->audio[i].pcm);
	for (uint32_t i = 0; i < a->ui_count; i++) free(a->ui[i].tex.argb);
	for (uint32_t i = 0; i < a->weapon_count; i++) {
		free(a->weapons[i].shoot_keys);
		free(a->weapons[i].reload_keys);
		free_tex_list(a->weapons[i].tex_count, a->weapons[i].textures);
		free_batches(a->weapons[i].batch_count, a->weapons[i].batches);
	}
	for (uint32_t i = 0; i < a->enemy_count; i++)
		free_rig(&a->enemies[i].rig);
	free_rig(&a->player_rig);
	for (uint32_t i = 0; i < a->skin_count; i++) free(a->skins[i].tex.argb);
	memset(a, 0, sizeof(*a));
}

int32_t pg3d_ui_find(const Pg3dAssets *a, const char *key)
{
	for (uint32_t i = 0; i < a->ui_count; i++) {
		if (strcmp(a->ui[i].key, key) == 0) return (int32_t)i;
	}
	return -1;
}

int32_t pg3d_enemy_skin_find(const Pg3dAssets *a, const char *model_name, int32_t skin_level)
{
	char want[48];
	snprintf(want, sizeof(want), "%s_Level%d", model_name, (int)skin_level);
	for (uint32_t i = 0; i < a->skin_count; i++) {
		if (strcmp(a->skins[i].name, want) == 0) return (int32_t)i;
	}
	for (uint32_t i = 0; i < a->skin_count; i++) {
		if (a->skins[i].level_num == skin_level) return (int32_t)i;
	}
	return -1;
}
