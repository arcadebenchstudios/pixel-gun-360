#include "src/pg3d_sim.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "engine/core/pg_math.h"
#include "engine/filesystem/pg_io.h"
#include "src/pg3d_audio.h"

static const float PLAYER_HALF_W = 0.36f;
static const float PLAYER_HEIGHT = 1.78f;
static const float PLAYER_EYE_Y  = 1.56f;
static const float MOVE_SPEED    = 5.8f;
static const float JUMP_SPEED    = 7.8f;
static const float GRAVITY       = 20.0f;

static const uint32_t k_pcolors[4] = { 0xFF38BDF8u, 0xFFFB7185u, 0xFF4ADE80u, 0xFFC084FCu };
static const uint32_t k_team_col[2] = { 0xFF38BDF8u, 0xFFFB7185u }; // 0=BLUE, 1=RED

static inline PgVec3 lh_forward(float yaw, float pitch)
{
	const float cp = cosf(pitch);
	return pg_v3(sinf(yaw) * cp, sinf(pitch), cosf(yaw) * cp);
}
static inline PgVec3 lh_forward_flat(float yaw) { return pg_v3(sinf(yaw), 0.0f, cosf(yaw)); }
static inline PgVec3 lh_right_flat(float yaw)   { return pg_v3(cosf(yaw), 0.0f, -sinf(yaw)); }

static int32_t find_audio(const Pg3dAssets *a, const char *name)
{
	for (uint32_t i = 0; i < a->audio_count; i++)
		if (strcmp(a->audio[i].name, name) == 0) return (int32_t)i;
	return -1;
}

static void set_banner(Pg3dGame *g, const char *msg, float dur)
{
	snprintf(g->event_banner, sizeof(g->event_banner), "%s", msg);
	g->event_timer = dur;
}

int32_t pg3d_enemies_to_kill(const Pg3dGame *g)
{
	return 50 + 50 * g->all_levels_completed;
}

// ---------- Fast 32x32 XZ Spatial Grid for Real Level Triangles (~500x faster CPU!) ----------
enum { GRID_N = 32, GRID_CELLS = GRID_N * GRID_N };

static struct {
	const Pg3dTri *src_tris;
	uint32_t src_count;
	float min_x, min_z, inv_cw, inv_cd;
	uint32_t cell_off[GRID_CELLS + 1];
	uint32_t *tri_idx;
} s_grid;

static void grid_rebuild(const Pg3dLevel *lv)
{
	if (!lv || !lv->loaded) return;
	if (s_grid.src_tris == lv->tri_cols && s_grid.src_count == lv->tri_col_count) return;
	free(s_grid.tri_idx);
	memset(&s_grid, 0, sizeof(s_grid));
	s_grid.src_tris = lv->tri_cols;
	s_grid.src_count = lv->tri_col_count;
	if (lv->tri_col_count == 0) return;

	s_grid.min_x = lv->bounds.min_x - 1.0f;
	s_grid.min_z = lv->bounds.min_z - 1.0f;
	const float sx = fmaxf(1.0f, (lv->bounds.max_x - lv->bounds.min_x) + 2.0f);
	const float sz = fmaxf(1.0f, (lv->bounds.max_z - lv->bounds.min_z) + 2.0f);
	s_grid.inv_cw = (float)GRID_N / sx;
	s_grid.inv_cd = (float)GRID_N / sz;

	// Pass 1: count entries per cell
	uint32_t counts[GRID_CELLS];
	memset(counts, 0, sizeof(counts));
	for (uint32_t i = 0; i < lv->tri_col_count; i++) {
		const Pg3dTri *tr = &lv->tri_cols[i];
		const float x0 = fminf(tr->a.x, fminf(tr->b.x, tr->c.x));
		const float x1 = fmaxf(tr->a.x, fmaxf(tr->b.x, tr->c.x));
		const float z0 = fminf(tr->a.z, fminf(tr->b.z, tr->c.z));
		const float z1 = fmaxf(tr->a.z, fmaxf(tr->b.z, tr->c.z));
		const int ix0 = pg_clampi((int)((x0 - s_grid.min_x) * s_grid.inv_cw), 0, GRID_N - 1);
		const int ix1 = pg_clampi((int)((x1 - s_grid.min_x) * s_grid.inv_cw), 0, GRID_N - 1);
		const int iz0 = pg_clampi((int)((z0 - s_grid.min_z) * s_grid.inv_cd), 0, GRID_N - 1);
		const int iz1 = pg_clampi((int)((z1 - s_grid.min_z) * s_grid.inv_cd), 0, GRID_N - 1);
		for (int iz = iz0; iz <= iz1; iz++)
			for (int ix = ix0; ix <= ix1; ix++)
				counts[iz * GRID_N + ix]++;
	}
	uint32_t total = 0;
	for (int c = 0; c < GRID_CELLS; c++) { s_grid.cell_off[c] = total; total += counts[c]; }
	s_grid.cell_off[GRID_CELLS] = total;

	s_grid.tri_idx = total ? (uint32_t *)malloc(total * sizeof(uint32_t)) : NULL;
	if (!s_grid.tri_idx) return;
	uint32_t cursor[GRID_CELLS];
	memcpy(cursor, s_grid.cell_off, sizeof(cursor));
	for (uint32_t i = 0; i < lv->tri_col_count; i++) {
		const Pg3dTri *tr = &lv->tri_cols[i];
		const float x0 = fminf(tr->a.x, fminf(tr->b.x, tr->c.x));
		const float x1 = fmaxf(tr->a.x, fmaxf(tr->b.x, tr->c.x));
		const float z0 = fminf(tr->a.z, fminf(tr->b.z, tr->c.z));
		const float z1 = fmaxf(tr->a.z, fmaxf(tr->b.z, tr->c.z));
		const int ix0 = pg_clampi((int)((x0 - s_grid.min_x) * s_grid.inv_cw), 0, GRID_N - 1);
		const int ix1 = pg_clampi((int)((x1 - s_grid.min_x) * s_grid.inv_cw), 0, GRID_N - 1);
		const int iz0 = pg_clampi((int)((z0 - s_grid.min_z) * s_grid.inv_cd), 0, GRID_N - 1);
		const int iz1 = pg_clampi((int)((z1 - s_grid.min_z) * s_grid.inv_cd), 0, GRID_N - 1);
		for (int iz = iz0; iz <= iz1; iz++)
			for (int ix = ix0; ix <= ix1; ix++)
				s_grid.tri_idx[cursor[iz * GRID_N + ix]++] = i;
	}
}

// ---------- Exact Geometry Helpers ----------
static bool ray_tri(PgVec3 orig, PgVec3 dir, const Pg3dTri *tr, float max_t, float *out_t)
{
	const PgVec3 e1 = pg_v3_sub(tr->b, tr->a);
	const PgVec3 e2 = pg_v3_sub(tr->c, tr->a);
	const PgVec3 h = pg_v3_cross(dir, e2);
	const float a = pg_v3_dot(e1, h);
	if (a > -1e-6f && a < 1e-6f) return false;
	const float f = 1.0f / a;
	const PgVec3 s = pg_v3_sub(orig, tr->a);
	const float u = f * pg_v3_dot(s, h);
	if (u < 0.0f || u > 1.0f) return false;
	const PgVec3 q = pg_v3_cross(s, e1);
	const float v = f * pg_v3_dot(dir, q);
	if (v < 0.0f || u + v > 1.0f) return false;
	const float t = f * pg_v3_dot(e2, q);
	if (t >= 0.0f && t <= max_t) { *out_t = t; return true; }
	return false;
}

static bool ray_aabb(PgVec3 orig, PgVec3 dir, PgVec3 mn, PgVec3 mx, float max_t, float *out_t)
{
	float tmin = 0.0f, tmax = max_t;
	const float o[3] = { orig.x, orig.y, orig.z };
	const float d[3] = { dir.x, dir.y, dir.z };
	const float lo[3] = { mn.x, mn.y, mn.z };
	const float hi[3] = { mx.x, mx.y, mx.z };
	for (int i = 0; i < 3; i++) {
		if (pg_absf(d[i]) < 1e-6f) {
			if (o[i] < lo[i] || o[i] > hi[i]) return false;
		} else {
			const float inv = 1.0f / d[i];
			float t1 = (lo[i] - o[i]) * inv;
			float t2 = (hi[i] - o[i]) * inv;
			if (t1 > t2) { float tmp = t1; t1 = t2; t2 = tmp; }
			if (t1 > tmin) tmin = t1;
			if (t2 < tmax) tmax = t2;
			if (tmin > tmax) return false;
		}
	}
	*out_t = tmin;
	return true;
}

// Ericson Real-Time Collision Detection: exact closest point on triangle (fixes City ghost-wall bugs!)
static PgVec3 closest_pt_tri(PgVec3 p, PgVec3 a, PgVec3 b, PgVec3 c)
{
	const PgVec3 ab = pg_v3_sub(b, a);
	const PgVec3 ac = pg_v3_sub(c, a);
	const PgVec3 ap = pg_v3_sub(p, a);
	const float d1 = pg_v3_dot(ab, ap), d2 = pg_v3_dot(ac, ap);
	if (d1 <= 0.0f && d2 <= 0.0f) return a;
	const PgVec3 bp = pg_v3_sub(p, b);
	const float d3 = pg_v3_dot(ab, bp), d4 = pg_v3_dot(ac, bp);
	if (d3 >= 0.0f && d4 <= d3) return b;
	const float vc = d1 * d4 - d3 * d2;
	if (vc <= 0.0f && d1 >= 0.0f && d3 <= 0.0f) return pg_v3_add(a, pg_v3_scale(ab, d1 / (d1 - d3)));
	const PgVec3 cp = pg_v3_sub(p, c);
	const float d5 = pg_v3_dot(ab, cp), d6 = pg_v3_dot(ac, cp);
	if (d6 >= 0.0f && d5 <= d6) return c;
	const float vb = d5 * d2 - d1 * d6;
	if (vb <= 0.0f && d2 >= 0.0f && d6 <= 0.0f) return pg_v3_add(a, pg_v3_scale(ac, d2 / (d2 - d6)));
	const float va = d3 * d6 - d5 * d4;
	if (va <= 0.0f && (d4 - d3) >= 0.0f && (d5 - d6) >= 0.0f)
		return pg_v3_add(b, pg_v3_scale(pg_v3_sub(c, b), (d4 - d3) / ((d4 - d3) + (d5 - d6))));
	const float denom = 1.0f / (va + vb + vc);
	return pg_v3_add(a, pg_v3_add(pg_v3_scale(ab, vb * denom), pg_v3_scale(ac, vc * denom)));
}

static bool raycast_level(const Pg3dLevel *lv, PgVec3 orig, PgVec3 dir, float max_t, float *out_t)
{
	grid_rebuild(lv);
	float best = max_t;
	bool hit = false;
	for (uint32_t i = 0; i < lv->box_col_count; i++) {
		const Pg3dAabb *b = &lv->box_cols[i];
		float t = best;
		if (ray_aabb(orig, dir, pg_v3(b->min_x, b->min_y, b->min_z), pg_v3(b->max_x, b->max_y, b->max_z), best, &t)) {
			best = t; hit = true;
		}
	}
	if (s_grid.tri_idx) {
		const float ex = orig.x + dir.x * max_t, ez = orig.z + dir.z * max_t;
		const int ix0 = pg_clampi((int)((fminf(orig.x, ex) - s_grid.min_x) * s_grid.inv_cw), 0, GRID_N - 1);
		const int ix1 = pg_clampi((int)((fmaxf(orig.x, ex) - s_grid.min_x) * s_grid.inv_cw), 0, GRID_N - 1);
		const int iz0 = pg_clampi((int)((fminf(orig.z, ez) - s_grid.min_z) * s_grid.inv_cd), 0, GRID_N - 1);
		const int iz1 = pg_clampi((int)((fmaxf(orig.z, ez) - s_grid.min_z) * s_grid.inv_cd), 0, GRID_N - 1);
		for (int iz = iz0; iz <= iz1; iz++) {
			for (int ix = ix0; ix <= ix1; ix++) {
				const int cell = iz * GRID_N + ix;
				const uint32_t s = s_grid.cell_off[cell], e = s_grid.cell_off[cell + 1];
				for (uint32_t k = s; k < e; k++) {
					float t = best;
					if (ray_tri(orig, dir, &lv->tri_cols[s_grid.tri_idx[k]], best, &t)) {
						best = t; hit = true;
					}
				}
			}
		}
	}
	*out_t = best;
	return hit;
}

static float sample_ground_y(const Pg3dLevel *lv, float x, float y, float z, float fallback_y)
{
	grid_rebuild(lv);
	const PgVec3 orig = pg_v3(x, y + 0.55f, z);
	const PgVec3 down = pg_v3(0.0f, -1.0f, 0.0f);
	float best_y = -1e9f;

	for (uint32_t i = 0; i < lv->box_col_count; i++) {
		const Pg3dAabb *b = &lv->box_cols[i];
		if (x >= b->min_x - 0.1f && x <= b->max_x + 0.1f && z >= b->min_z - 0.1f && z <= b->max_z + 0.1f) {
			if (b->max_y <= y + 0.55f && b->max_y > best_y) best_y = b->max_y;
		}
	}
	if (s_grid.tri_idx) {
		const int ix = pg_clampi((int)((x - s_grid.min_x) * s_grid.inv_cw), 0, GRID_N - 1);
		const int iz = pg_clampi((int)((z - s_grid.min_z) * s_grid.inv_cd), 0, GRID_N - 1);
		const int cell = iz * GRID_N + ix;
		const uint32_t s = s_grid.cell_off[cell], e = s_grid.cell_off[cell + 1];
		for (uint32_t k = s; k < e; k++) {
			const Pg3dTri *tr = &lv->tri_cols[s_grid.tri_idx[k]];
			float t = 18.0f;
			if (ray_tri(orig, down, tr, 18.0f, &t)) {
				const float hy = orig.y - t;
				if (hy > best_y && hy <= y + 0.55f) best_y = hy;
			}
		}
	}
	return (best_y > -1e8f) ? best_y : fallback_y;
}

// Smooth sphere-vs-triangle & AABB wall slide (fixes City clipping AND stuck ghost corners!)
static bool resolve_walls(const Pg3dLevel *lv, PgVec3 *pos, float radius)
{
	grid_rebuild(lv);
	bool hit_any = false;
	const float waist_y = pos->y + 1.0f;
	for (int iter = 0; iter < 2; iter++) {
		// BoxColliders
		for (uint32_t i = 0; i < lv->box_col_count; i++) {
			const Pg3dAabb *b = &lv->box_cols[i];
			if (b->max_y - pos->y <= 0.55f) continue; // steppable curb/ledge
			if (waist_y < b->min_y || waist_y > b->max_y + 0.25f) continue;
			const float cx = pg_clampf(pos->x, b->min_x, b->max_x);
			const float cz = pg_clampf(pos->z, b->min_z, b->max_z);
			const float dx = pos->x - cx, dz = pos->z - cz;
			const float d2 = dx * dx + dz * dz;
			if (d2 < radius * radius) {
				hit_any = true;
				if (d2 > 1e-6f) {
					const float d = sqrtf(d2);
					const float push = radius - d;
					pos->x += (dx / d) * push;
					pos->z += (dz / d) * push;
				} else {
					const float lx = pos->x - b->min_x, rx = b->max_x - pos->x;
					const float lz = pos->z - b->min_z, rz = b->max_z - pos->z;
					const float m = fminf(fminf(lx, rx), fminf(lz, rz));
					if (m == lx) pos->x = b->min_x - radius;
					else if (m == rx) pos->x = b->max_x + radius;
					else if (m == lz) pos->z = b->min_z - radius;
					else pos->z = b->max_z + radius;
				}
			}
		}
		// Spatial-grid real MeshCollider walls (exact closest-point-on-triangle!)
		if (s_grid.tri_idx) {
			const int ix0 = pg_clampi((int)((pos->x - radius - s_grid.min_x) * s_grid.inv_cw), 0, GRID_N - 1);
			const int ix1 = pg_clampi((int)((pos->x + radius - s_grid.min_x) * s_grid.inv_cw), 0, GRID_N - 1);
			const int iz0 = pg_clampi((int)((pos->z - radius - s_grid.min_z) * s_grid.inv_cd), 0, GRID_N - 1);
			const int iz1 = pg_clampi((int)((pos->z + radius - s_grid.min_z) * s_grid.inv_cd), 0, GRID_N - 1);
			for (int iz = iz0; iz <= iz1; iz++) {
				for (int ix = ix0; ix <= ix1; ix++) {
					const int cell = iz * GRID_N + ix;
					const uint32_t s = s_grid.cell_off[cell], e = s_grid.cell_off[cell + 1];
					for (uint32_t k = s; k < e; k++) {
						const Pg3dTri *tr = &lv->tri_cols[s_grid.tri_idx[k]];
						const float maxy = fmaxf(tr->a.y, fmaxf(tr->b.y, tr->c.y));
						const float miny = fminf(tr->a.y, fminf(tr->b.y, tr->c.y));
						if (maxy < pos->y + 0.55f || miny > pos->y + 1.60f) continue;
						const PgVec3 n = pg_v3_cross(pg_v3_sub(tr->b, tr->a), pg_v3_sub(tr->c, tr->a));
						const float nlen = pg_v3_len(n);
						if (nlen < 1e-5f || pg_absf(n.y) / nlen > 0.65f) continue; // skip floors & ceilings
						const PgVec3 waist = pg_v3(pos->x, waist_y, pos->z);
						const PgVec3 cp = closest_pt_tri(waist, tr->a, tr->b, tr->c);
						const float dx = waist.x - cp.x, dz = waist.z - cp.z;
						const float d2 = dx * dx + dz * dz;
						if (d2 < radius * radius) {
							hit_any = true;
							if (d2 > 1e-6f) {
								const float d = sqrtf(d2);
								const float push = (radius - d) * 1.02f;
								pos->x += (dx / d) * push;
								pos->z += (dz / d) * push;
							} else {
								const float hn = sqrtf(n.x * n.x + n.z * n.z);
								if (hn > 1e-4f) { pos->x += (n.x / hn) * radius; pos->z += (n.z / hn) * radius; }
							}
						}
					}
				}
			}
		}
	}
	pos->x = pg_clampf(pos->x, lv->bounds.min_x + 0.5f, lv->bounds.max_x - 0.5f);
	pos->z = pg_clampf(pos->z, lv->bounds.min_z + 0.5f, lv->bounds.max_z - 0.5f);
	return hit_any;
}

static void add_tracer(Pg3dGame *g, PgVec3 a, PgVec3 b)
{
	for (int i = 0; i < PG3D_MAX_TRACERS; i++) {
		if (!g->tracers[i].active) {
			g->tracers[i].active = true;
			g->tracers[i].a = a;
			g->tracers[i].b = b;
			g->tracers[i].timer = 0.06f;
			return;
		}
	}
}

static void reset_player_weapons(Pg3dGame *g, Pg3dPlayer *p)
{
	memset(p->owned, 0, sizeof(p->owned));
	for (uint32_t w = 0; w < g->assets->weapon_count; w++) {
		const Pg3dWeaponDef *wd = &g->assets->weapons[w];
		p->clip[w] = wd->clip_size;
		p->backpack[w] = wd->initial_ammo;
		if (g->unlock_all_weapons || g->mode != PG3D_MODE_COOP) {
			p->owned[w] = true;
			p->backpack[w] = wd->max_ammo;
		}
	}
	p->owned[0] = true;
	if (g->assets->weapon_count > 5) p->owned[5] = true;
	p->cur_weapon = 0;
	p->shoot_timer = 0.0f;
	p->reload_timer = 0.0f;
	p->gun_flash_timer = 0.0f;
	p->melee_pending_timer = 0.0f;
	p->melee_target_enemy = -1;
	p->melee_target_player = -1;
}

static PgVec3 pick_team_spawn(const Pg3dLevel *lv, int32_t team, int32_t slot, bool ctf)
{
	if (ctf && team == 1 && lv->enemy_zone_count > 0) {
		// Pick the enemy zone farthest from BLUE base (player_spawn)
		int best = 0; float bd = -1.0f;
		for (uint32_t i = 0; i < lv->enemy_zone_count; i++) {
			const Pg3dZone *z = &lv->enemy_zones[i];
			const float cx = z->x + z->w * 0.5f, cz = z->z + z->d * 0.5f;
			const float d = (cx - lv->player_spawn.x)*(cx - lv->player_spawn.x) + (cz - lv->player_spawn.z)*(cz - lv->player_spawn.z);
			if (d > bd) { bd = d; best = (int)i; }
		}
		const Pg3dZone *z = &lv->enemy_zones[best];
		return pg_v3(z->x + z->w * 0.5f + ((slot & 1) ? 1.0f : -1.0f), z->y + 0.5f, z->z + z->d * 0.5f + (slot >= 2 ? 1.0f : -1.0f));
	}
	if (!ctf && slot > 0 && lv->enemy_zone_count > 0) {
		const Pg3dZone *z = &lv->enemy_zones[(slot * 3) % lv->enemy_zone_count];
		return pg_v3(z->x + z->w * 0.5f, z->y + 0.5f, z->z + z->d * 0.5f);
	}
	return pg_v3(lv->player_spawn.x + ((slot & 1) ? 1.2f : -1.2f) * (slot > 0 ? 1.0f : 0.0f),
		lv->player_spawn.y,
		lv->player_spawn.z + (slot >= 2 ? -1.2f : 0.0f));
}

static void spawn_player_at_level(Pg3dGame *g, int32_t idx, bool preserve_health)
{
	Pg3dPlayer *p = &g->players[idx];
	const Pg3dLevel *lv = &g->assets->active_level;
	p->active = (idx < g->local_players);
	p->local_idx = idx;
	p->pad_idx = idx;
	p->team = idx & 1;
	snprintf(p->name, sizeof(p->name), "P%d", idx + 1);
	p->color_argb = (g->mode == PG3D_MODE_CTF) ? k_team_col[p->team] : k_pcolors[idx];

	const PgVec3 sp = pick_team_spawn(lv, p->team, idx, g->mode == PG3D_MODE_CTF);
	// Probe from sp.y (not sp.y+1.0f) so low-ceiling indoor maps like HOSPITAL (roof at 3.0m) spawn INSIDE on the floor!
	const float gy = sample_ground_y(lv, sp.x, sp.y, sp.z, lv->player_spawn.y);
	p->pos = pg_v3(sp.x, gy > -1e5f ? gy : sp.y, sp.z);
	p->vel = pg_v3(0, 0, 0);
	p->yaw = (g->mode == PG3D_MODE_CTF && p->team == 1) ? lv->player_yaw + PG_PI : lv->player_yaw;
	p->pitch = 0.0f;
	p->grounded = true;
	p->alive = true;
	p->max_health = PG3D_MAX_PLAYER_HEALTH;
	if (!preserve_health || p->health <= 0) p->health = p->max_health;
	p->hurt_flash = 0.0f;
	p->revive_timer = 0.0f;
}

static void init_flags(Pg3dGame *g)
{
	const Pg3dLevel *lv = &g->assets->active_level;
	if (g->mode != PG3D_MODE_CTF || !lv->loaded) return;
	for (int t = 0; t < 2; t++) {
		Pg3dFlag *fl = &g->flags[t];
		const PgVec3 bp = pick_team_spawn(lv, t, 0, true);
		const float gy = sample_ground_y(lv, bp.x, bp.y, bp.z, lv->player_spawn.y);
		fl->base_pos = pg_v3(bp.x, gy > -1e5f ? gy : bp.y, bp.z);
		fl->pos = fl->base_pos;
		fl->state = PG3D_FLAG_AT_BASE;
		fl->carrier_is_bot = false;
		fl->carrier_idx = -1;
		fl->return_timer = 0.0f;
	}
}

static void spawn_bot(Pg3dGame *g, int32_t bi)
{
	Pg3dBot *b = &g->bots[bi];
	const Pg3dLevel *lv = &g->assets->active_level;
	b->active = (g->mode != PG3D_MODE_COOP && bi < g->bot_count);
	if (!b->active) return;
	b->team = bi & 1;
	snprintf(b->name, sizeof(b->name), "BOT %d", bi + 1);
	b->color_argb = (g->mode == PG3D_MODE_CTF) ? k_team_col[b->team] : 0xFFF59E0Bu;
	const PgVec3 sp = pick_team_spawn(lv, b->team, bi + 1, g->mode == PG3D_MODE_CTF);
	const float gy = sample_ground_y(lv, sp.x, sp.y, sp.z, lv->player_spawn.y);
	b->pos = pg_v3(sp.x, gy > -1e5f ? gy : sp.y, sp.z);
	b->ground_y = b->pos.y;
	b->vel = pg_v3(0, 0, 0);
	b->grounded = true;
	b->last_pos = b->pos;
	b->stuck_timer = 0.0f;
	b->stuck_count = 0;
	b->has_waypoint = false;
	b->strafe_dir = (pg_rng_next(&g->rng) & 1) ? 1.0f : -1.0f;
	b->strafe_timer = pg_rng_range(&g->rng, 0.7f, 2.2f);
	b->dodge_cd = 0.0f;
	b->burst_timer = 0.0f;
	b->swing_timer = 0.0f;
	b->reload_timer = 0.0f;
	b->evading = false;
	// Balanced roles: in CTF at most 1 bot per team (bi==2 or 3) guards base; everyone else pushes the flag!
	if (g->mode == PG3D_MODE_CTF)
		b->strategy = (bi == 2 || bi == 3) ? 3u : (uint8_t)(pg_rng_next(&g->rng) % 3);
	else
		b->strategy = (uint8_t)(pg_rng_next(&g->rng) & 3);
	b->speed_scale = pg_rng_range(&g->rng, 0.94f, 1.12f);
	b->flank_side = (pg_rng_next(&g->rng) & 1) ? 1.0f : -1.0f;
	b->strategy_timer = pg_rng_range(&g->rng, 5.0f, 11.0f);
	b->avoid_yaw = 0.0f;
	b->avoid_timer = 0.0f;
	b->detour_pos = b->pos;
	b->detour_timer = 0.0f;
	b->wander_yaw = pg_rng_range(&g->rng, -0.22f, 0.22f);
	b->wander_timer = pg_rng_range(&g->rng, 1.2f, 3.0f);
	b->yaw = pg_rng_range(&g->rng, -PG_PI, PG_PI);
	b->patrol_dir = lh_forward_flat(b->yaw);
	b->patrol_timer = pg_rng_range(&g->rng, 1.5f, 3.5f);
	b->alive = true;
	b->health = PG3D_MAX_PLAYER_HEALTH;
	b->max_health = PG3D_MAX_PLAYER_HEALTH;
	b->respawn_timer = 0.0f;
	// Pick a real ranged firearm (never stick bots permanently with melee!)
	static const int32_t k_bot_wpns[7] = { 0, 1, 2, 4, 6, 7, 13 };
	const int32_t pick = k_bot_wpns[pg_rng_next(&g->rng) % 7];
	b->weapon_idx = (pick < (int32_t)g->assets->weapon_count) ? pick : 0;
	b->ammo_left = g->assets->weapons[b->weapon_idx].clip_size;
	if (b->ammo_left <= 0) b->ammo_left = 12;
	b->fire_cd = pg_rng_range(&g->rng, 0.4f, 0.9f);
	b->hurt_flash = 0.0f;
}

static void drop_flag_if_carrier(Pg3dGame *g, bool is_bot, int32_t idx, PgVec3 pos)
{
	if (g->mode != PG3D_MODE_CTF) return;
	for (int f = 0; f < 2; f++) {
		Pg3dFlag *fl = &g->flags[f];
		if (fl->state == PG3D_FLAG_CARRIED && fl->carrier_is_bot == is_bot && fl->carrier_idx == idx) {
			fl->state = PG3D_FLAG_DROPPED;
			fl->pos = pos;
			fl->return_timer = 15.0f;
			set_banner(g, f == 0 ? "BLUE FLAG DROPPED!" : "RED FLAG DROPPED!", 2.5f);
		}
	}
}

static void spawn_enemy(Pg3dGame *g)
{
	const Pg3dLevel *lv = &g->assets->active_level;
	if (lv->enemy_zone_count == 0 || g->assets->enemy_count == 0) return;
	int slot = -1;
	for (int i = 0; i < PG3D_MAX_ENEMIES_LIVE; i++) if (!g->enemies[i].active) { slot = i; break; }
	if (slot < 0) return;
	const int32_t ti = pg_clampi(lv->zombie_types[g->rng % 3], 0, (int32_t)g->assets->enemy_count - 1);
	const Pg3dEnemyDef *ed = &g->assets->enemies[ti];
	const Pg3dZone *z = &lv->enemy_zones[g->rng % lv->enemy_zone_count];
	const float sx = z->x + pg_rng_range(&g->rng, 0.2f, fmaxf(0.3f, z->w - 0.2f));
	const float sz = z->z + pg_rng_range(&g->rng, 0.2f, fmaxf(0.3f, z->d - 0.2f));
	const float sy = sample_ground_y(lv, sx, z->y + 1.5f, sz, lv->player_spawn.y);
	Pg3dEnemy *e = &g->enemies[slot];
	memset(e, 0, sizeof(*e));
	e->active = true; e->alive = true; e->type_idx = ti;
	e->skin_idx = pg3d_enemy_skin_find(g->assets, ed->model_name, lv->skin_level);
	e->pos = pg_v3(sx, sy, sz); e->last_gx = sx; e->last_gz = sz;
	e->yaw = pg_rng_range(&g->rng, -PG_PI, PG_PI);
	e->health = ed->health; e->max_health = ed->health;
	e->speed = ed->walk_speed;
	e->target_player = -1;
	e->patrol_dir = lh_forward_flat(e->yaw);
	e->patrol_timer = pg_rng_range(&g->rng, 1.5f, 4.0f);
	g->live_zombies++;
}

static void spawn_bonus(Pg3dGame *g, bool force_weapon)
{
	const Pg3dLevel *lv = &g->assets->active_level;
	if (lv->bonus_zone_count == 0) return;
	int slot = -1;
	for (int i = 0; i < PG3D_MAX_BONUSES; i++) if (!g->bonuses[i].active) { slot = i; break; }
	if (slot < 0) return;
	const Pg3dZone *z = &lv->bonus_zones[g->rng % lv->bonus_zone_count];
	const float bx = z->x + pg_rng_range(&g->rng, 0.3f, fmaxf(0.4f, z->w - 0.3f));
	const float bz = z->z + pg_rng_range(&g->rng, 0.3f, fmaxf(0.4f, z->d - 0.3f));
	const float by = sample_ground_y(lv, bx, z->y + 1.5f, bz, lv->player_spawn.y);
	Pg3dBonus *b = &g->bonuses[slot];
	b->active = true; b->pos = pg_v3(bx, by, bz); b->spin = 0.0f;
	if (!force_weapon) {
		b->kind = ((g->rng % 11) > 8) ? PG3D_BONUS_HEALTH : PG3D_BONUS_AMMO;
		b->weapon_idx = -1;
	} else {
		b->kind = PG3D_BONUS_WEAPON;
		b->weapon_idx = (int32_t)(g->rng % g->assets->weapon_count);
		g->last_bonus_weapon = b->weapon_idx;
	}
}

void pg3d_sim_init(Pg3dGame *g, Pg3dAssets *assets)
{
	memset(g, 0, sizeof(*g));
	g->assets = assets;
	g->rng = 0x20130502u;
	g->scene = PG3D_SCENE_MENU;
	g->local_players = 1;
	g->mode = PG3D_MODE_COOP;
	g->pvp_mode = false;
	g->bot_count = 4; // toggleable OFF / 4 / 6 / 8 in Lobby!
	g->sensitivity = 1.0f;
	g->spawn_interval = 10.0f;
	g->last_bonus_weapon = -1;
	g->winner_team = -1;
	g->sfx_menu_music = find_audio(assets, "menu_music.mp3");
	g->sfx_ammo_bonus = find_audio(assets, "ammo_bonus.wav");
	g->sfx_life_bonus = find_audio(assets, "life_bonus.wav");
	g->sfx_change_weapon = find_audio(assets, "reload.wav");
	pg3d_audio_set_music(g->sfx_menu_music, 0.36f);
}

void pg3d_sim_enter_level(Pg3dGame *g, int32_t level_idx, bool preserve_health)
{
	if (level_idx >= g->assets->level_count) { level_idx = 0; g->all_levels_completed++; }
	g->current_level = level_idx;
	g->pvp_mode = (g->mode != PG3D_MODE_COOP);
	memset(g->enemies, 0, sizeof(g->enemies));
	memset(g->bots, 0, sizeof(g->bots));
	memset(g->bonuses, 0, sizeof(g->bonuses));
	memset(g->tracers, 0, sizeof(g->tracers));
	g->live_zombies = 0; g->dead_zombies = 0; g->dead_since_fast = 0;
	g->portal_active = false;
	g->team_score[0] = 0; g->team_score[1] = 0;
	g->winner_team = -1;
	g->match_timer = (float)PG3D_MATCH_TIME_SEC;
	g->event_timer = 0.0f;
	g->spawn_interval = fmaxf(1.0f, 10.0f - (float)g->all_levels_completed);
	g->spawn_timer = 0.5f;
	g->bonus_timer = 8.0f;
	g->weapon_bonus_timer = 14.0f;
	g->request_level_reload = true;
	g->loading_timer = 1.6f;
	g->scene = PG3D_SCENE_LOADING;

	if (g->assets->active_level.loaded) {
		grid_rebuild(&g->assets->active_level);
		for (int32_t i = 0; i < PG_MAX_LOCAL_PLAYERS; i++) {
			spawn_player_at_level(g, i, preserve_health);
			if (!preserve_health) reset_player_weapons(g, &g->players[i]);
		}
		init_flags(g);
		for (int32_t b = 0; b < PG3D_MAX_BOTS; b++) spawn_bot(g, b);
	}
}

void pg3d_sim_start_campaign(Pg3dGame *g, int32_t start_level)
{
	g->all_levels_completed = 0;
	g->score = 0;
	for (int32_t i = 0; i < PG_MAX_LOCAL_PLAYERS; i++) {
		g->players[i].kills = 0; g->players[i].deaths = 0;
		reset_player_weapons(g, &g->players[i]);
	}
	pg3d_sim_enter_level(g, start_level, false);
}

static void damage_enemy(Pg3dGame *g, int32_t e_idx, float dmg, int32_t attacker_idx)
{
	Pg3dEnemy *e = &g->enemies[e_idx];
	if (!e->active || !e->alive) return;
	const Pg3dEnemyDef *ed = &g->assets->enemies[e->type_idx];
	e->health -= dmg; e->hit_flash = 0.125f; e->aggro = true; e->target_player = attacker_idx;
	if (e->health <= 0.0f) {
		e->health = 0.0f; e->alive = false; e->falling = true; e->death_timer = 1.4f;
		g->live_zombies--; g->dead_zombies++; g->dead_since_fast++;
		if (g->dead_since_fast == 12) { if (g->spawn_interval > 5.0f) g->spawn_interval -= 5.0f; g->dead_since_fast = 0; }
		g->score += ed->score_per_kill;
		if (g->score > g->best_score) g->best_score = g->score;
		pg3d_audio_play_sfx(ed->sfx_death, 0.72f, 0.0f);
		if (g->dead_zombies >= pg3d_enemies_to_kill(g) && g->mode == PG3D_MODE_COOP) g->portal_active = true;
	} else {
		g->score += 5;
		if (g->score > g->best_score) g->best_score = g->score;
		pg3d_audio_play_sfx(ed->sfx_hurt, 0.55f, 0.0f);
	}
}

static void damage_player(Pg3dGame *g, int32_t p_idx, int32_t dmg, bool by_bot, int32_t attacker_idx)
{
	Pg3dPlayer *p = &g->players[p_idx];
	if (!p->active || !p->alive) return;
	p->health -= dmg; p->hurt_flash = 0.35f;
	if (p->pad_idx >= 0) pg_input_set_rumble(p->pad_idx, 0.55f, 0.35f);
	if (p->health <= 0) {
		p->health = 0; p->alive = false; p->deaths++;
		drop_flag_if_carrier(g, false, p_idx, p->pos);
		p->revive_timer = (g->mode != PG3D_MODE_COOP) ? 2.5f : 8.0f;
		if (g->mode == PG3D_MODE_DM) {
			if (by_bot && attacker_idx >= 0) g->bots[attacker_idx].kills++;
			else if (!by_bot && attacker_idx >= 0) { g->players[attacker_idx].kills++; g->score++; }
		}
	}
}

static void damage_bot(Pg3dGame *g, int32_t b_idx, int32_t dmg, bool by_bot, int32_t attacker_idx)
{
	Pg3dBot *b = &g->bots[b_idx];
	if (!b->active || !b->alive) return;
	b->health -= dmg; b->hurt_flash = 0.25f;
	if (b->health <= 0) {
		b->health = 0; b->alive = false; b->deaths++; b->respawn_timer = 2.5f;
		drop_flag_if_carrier(g, true, b_idx, b->pos);
		if (by_bot && attacker_idx >= 0) g->bots[attacker_idx].kills++;
		else if (!by_bot && attacker_idx >= 0) { g->players[attacker_idx].kills++; g->score++; }
	}
}

static void reload_player(Pg3dGame *g, Pg3dPlayer *p)
{
	const Pg3dWeaponDef *wd = &g->assets->weapons[p->cur_weapon];
	if (wd->is_melee || p->reload_timer > 0.0f) return;
	if (p->backpack[p->cur_weapon] <= 0 || p->clip[p->cur_weapon] >= wd->clip_size) return;
	p->reload_timer = wd->reload_len;
	const int32_t need = wd->clip_size - p->clip[p->cur_weapon];
	const int32_t take = (need < p->backpack[p->cur_weapon]) ? need : p->backpack[p->cur_weapon];
	p->clip[p->cur_weapon] += take;
	p->backpack[p->cur_weapon] -= take;
	pg3d_audio_play_sfx(wd->sfx_reload, 0.72f, 0.0f);
}

void pg3d_sim_shoot(Pg3dGame *g, int32_t p_idx)
{
	Pg3dPlayer *p = &g->players[p_idx];
	if (!p->active || !p->alive || p->shoot_timer > 0.0f || p->reload_timer > 0.0f) return;
	const Pg3dWeaponDef *wd = &g->assets->weapons[p->cur_weapon];
	if (!wd->is_melee) {
		if (p->clip[p->cur_weapon] <= 0) {
			pg3d_audio_play_sfx(wd->sfx_empty, 0.55f, 0.0f);
			p->shoot_timer = 0.25f; reload_player(g, p); return;
		}
		p->clip[p->cur_weapon]--; p->gun_flash_timer = 0.10f;
	}
	p->shoot_timer = wd->shoot_len > 0.05f ? wd->shoot_len : 0.15f;
	pg3d_audio_play_sfx(wd->sfx_shoot, 0.78f, 0.0f);
	if (p->pad_idx >= 0) pg_input_set_rumble(p->pad_idx, 0.12f, 0.30f);

	const float dmg = (float)wd->damage + pg_rng_range(&g->rng, wd->dmg_range_min, wd->dmg_range_max);
	const int32_t pdmg = (dmg >= 90.0f) ? 3 : (dmg >= 45.0f ? 2 : 1);
	const PgVec3 eye = pg_v3(p->pos.x, p->pos.y + PLAYER_EYE_Y, p->pos.z);
	const PgVec3 fwd = lh_forward(p->yaw, p->pitch);

	if (wd->is_melee) {
		int32_t best_e = -1; float best_d = 1e9f;
		for (int i = 0; i < PG3D_MAX_ENEMIES_LIVE; i++) {
			const Pg3dEnemy *e = &g->enemies[i];
			if (!e->active || !e->alive) continue;
			const float d = pg_v3_len(pg_v3_sub(e->pos, p->pos));
			if (d < best_d && d < wd->range) { best_d = d; best_e = i; }
		}
		if (best_e >= 0) { p->melee_target_enemy = best_e; p->melee_pending_timer = wd->shoot_len * 0.57f; }
		else if (g->mode != PG3D_MODE_COOP) {
			for (int b = 0; b < PG3D_MAX_BOTS; b++) {
				if (!g->bots[b].active || !g->bots[b].alive) continue;
				if (g->mode == PG3D_MODE_CTF && g->bots[b].team == p->team) continue;
				if (pg_v3_len(pg_v3_sub(g->bots[b].pos, p->pos)) < wd->range + 0.6f) { damage_bot(g, b, pdmg + 2, false, p_idx); break; }
			}
		}
		return;
	}

	float best_t = 100.0f;
	(void)raycast_level(&g->assets->active_level, eye, fwd, 100.0f, &best_t);
	int32_t hit_e = -1, hit_p = -1, hit_b = -1;
	for (int i = 0; i < PG3D_MAX_ENEMIES_LIVE; i++) {
		const Pg3dEnemy *e = &g->enemies[i];
		if (!e->active || !e->alive) continue;
		const Pg3dEnemyDef *ed = &g->assets->enemies[e->type_idx];
		float t = best_t; const float hw = ed->height > 2.8f ? 0.85f : 0.48f;
		if (ray_aabb(eye, fwd, pg_v3(e->pos.x-hw, e->pos.y, e->pos.z-hw), pg_v3(e->pos.x+hw, e->pos.y+ed->height, e->pos.z+hw), best_t, &t)) {
			best_t = t; hit_e = i; hit_p = -1; hit_b = -1;
		}
	}
	if (g->mode != PG3D_MODE_COOP) {
		for (int i = 0; i < g->local_players; i++) {
			if (i == p_idx || !g->players[i].alive) continue;
			if (g->mode == PG3D_MODE_CTF && g->players[i].team == p->team) continue;
			float t = best_t; const PgVec3 op = g->players[i].pos;
			if (ray_aabb(eye, fwd, pg_v3(op.x-0.4f, op.y, op.z-0.4f), pg_v3(op.x+0.4f, op.y+PLAYER_HEIGHT, op.z+0.4f), best_t, &t)) {
				best_t = t; hit_p = i; hit_e = -1; hit_b = -1;
			}
		}
		for (int b = 0; b < PG3D_MAX_BOTS; b++) {
			if (!g->bots[b].active || !g->bots[b].alive) continue;
			if (g->mode == PG3D_MODE_CTF && g->bots[b].team == p->team) continue;
			float t = best_t; const PgVec3 op = g->bots[b].pos;
			if (ray_aabb(eye, fwd, pg_v3(op.x-0.4f, op.y, op.z-0.4f), pg_v3(op.x+0.4f, op.y+PLAYER_HEIGHT, op.z+0.4f), best_t, &t)) {
				best_t = t; hit_b = b; hit_e = -1; hit_p = -1;
			}
		}
	}
	if (hit_e >= 0) damage_enemy(g, hit_e, dmg, p_idx);
	else if (hit_p >= 0) damage_player(g, hit_p, pdmg, false, p_idx);
	else if (hit_b >= 0) damage_bot(g, hit_b, pdmg, false, p_idx);
	add_tracer(g, pg_v3_add(eye, pg_v3_add(pg_v3_scale(fwd, 0.55f), pg_v3_scale(lh_right_flat(p->yaw), 0.18f))),
		pg_v3_add(eye, pg_v3_scale(fwd, best_t)));
}

static void cycle_weapon(Pg3dGame *g, Pg3dPlayer *p, int32_t dir)
{
	const int32_t wc = (int32_t)g->assets->weapon_count;
	for (int32_t step = 1; step <= wc; step++) {
		const int32_t idx = (p->cur_weapon + dir * step + wc * 2) % wc;
		if (p->owned[idx]) {
			if (idx != p->cur_weapon) {
				p->cur_weapon = idx; p->reload_timer = 0.0f; p->shoot_timer = 0.12f;
				pg3d_audio_play_sfx(g->sfx_change_weapon, 0.35f, 0.0f);
			}
			return;
		}
	}
}

static void check_ctf_flags(Pg3dGame *g, bool is_bot, int32_t idx, int32_t team, PgVec3 pos)
{
	if (g->mode != PG3D_MODE_CTF) return;
	for (int f = 0; f < 2; f++) {
		Pg3dFlag *fl = &g->flags[f];
		const float dx = pos.x - fl->pos.x, dz = pos.z - fl->pos.z;
		const float dist = sqrtf(dx * dx + dz * dz);
		if (f != team) {
			// Enemy flag: pick up if at base or dropped!
			if (fl->state != PG3D_FLAG_CARRIED && dist < 1.8f) {
				fl->state = PG3D_FLAG_CARRIED;
				fl->carrier_is_bot = is_bot;
				fl->carrier_idx = idx;
				set_banner(g, team == 0 ? "BLUE STOLE RED FLAG!" : "RED STOLE BLUE FLAG!", 2.5f);
			}
		} else {
			// Friendly flag: return if dropped; score if carrying enemy flag and own flag at base!
			if (fl->state == PG3D_FLAG_DROPPED && dist < 1.8f) {
				fl->state = PG3D_FLAG_AT_BASE; fl->pos = fl->base_pos;
				set_banner(g, team == 0 ? "BLUE FLAG RETURNED!" : "RED FLAG RETURNED!", 2.0f);
			} else if (fl->state == PG3D_FLAG_AT_BASE) {
				Pg3dFlag *ef = &g->flags[1 - team];
				const float bdx = pos.x - fl->base_pos.x, bdz = pos.z - fl->base_pos.z;
				if (ef->state == PG3D_FLAG_CARRIED && ef->carrier_is_bot == is_bot && ef->carrier_idx == idx
					&& sqrtf(bdx * bdx + bdz * bdz) < 2.2f) {
					ef->state = PG3D_FLAG_AT_BASE; ef->pos = ef->base_pos; ef->carrier_idx = -1;
					g->team_score[team]++;
					g->score += 100;
					set_banner(g, team == 0 ? "BLUE TEAM SCORES!" : "RED TEAM SCORES!", 3.0f);
					pg3d_audio_play_sfx(g->sfx_life_bonus, 0.85f, 0.0f);
					if (g->team_score[team] >= PG3D_CTF_WIN_SCORE) {
						g->winner_team = team; g->scene = PG3D_SCENE_RESULTS;
					}
				}
			}
		}
	}
}

static void update_player(Pg3dGame *g, int32_t idx, const PgPadState pads[PG_MAX_LOCAL_PLAYERS], float dt)
{
	Pg3dPlayer *p = &g->players[idx];
	if (!p->active) return;
	if (p->shoot_timer > 0.0f) p->shoot_timer -= dt;
	if (p->reload_timer > 0.0f) p->reload_timer -= dt;
	if (p->gun_flash_timer > 0.0f) p->gun_flash_timer -= dt;
	if (p->hurt_flash > 0.0f) p->hurt_flash -= dt;
	if (p->melee_pending_timer > 0.0f) {
		p->melee_pending_timer -= dt;
		if (p->melee_pending_timer <= 0.0f && p->melee_target_enemy >= 0) {
			const Pg3dWeaponDef *wd = &g->assets->weapons[p->cur_weapon];
			damage_enemy(g, p->melee_target_enemy, (float)wd->damage, idx);
			p->melee_target_enemy = -1;
		}
	}
	if (!p->alive) {
		if (g->mode != PG3D_MODE_COOP) {
			p->revive_timer -= dt;
			if (p->revive_timer <= 0.0f) spawn_player_at_level(g, idx, false);
		} else if (g->local_players > 1) {
			bool any_up = false;
			for (int i = 0; i < g->local_players; i++) if (g->players[i].alive) any_up = true;
			if (any_up) { p->revive_timer -= dt; if (p->revive_timer <= 0.0f) { spawn_player_at_level(g, idx, false); p->health = 5; } }
		}
		return;
	}

	const Pg3dLevel *lv = &g->assets->active_level;
	const Pg3dWeaponDef *wd = &g->assets->weapons[p->cur_weapon];
	PgVec3 wish = pg_v3(0, 0, 0);
	if (p->pad_idx >= 0 && p->pad_idx < PG_MAX_LOCAL_PLAYERS && pads[p->pad_idx].connected) {
		const PgPadState *pad = &pads[p->pad_idx];
		const float ysign = g->invert_y[idx] ? -1.0f : 1.0f;
		p->yaw += pad->look_x * 2.8f * g->sensitivity * dt;
		p->pitch = pg_clampf(p->pitch + pad->look_y * 2.3f * g->sensitivity * ysign * dt, -1.25f, 1.25f);
		wish = pg_v3_add(pg_v3_scale(lh_forward_flat(p->yaw), pad->move_y),
		                 pg_v3_scale(lh_right_flat(p->yaw), pad->move_x));
		if (p->grounded) p->coyote_t = 0.10f;
		else if (p->coyote_t > 0.0f) p->coyote_t -= dt;
		if (pad->jump_pressed && p->coyote_t > 0.0f) { p->vel.y = JUMP_SPEED; p->grounded = false; p->coyote_t = 0.0f; }
		if (pad->next_wpn_pressed) cycle_weapon(g, p, 1);
		if (pad->prev_wpn_pressed) cycle_weapon(g, p, -1);
		if (pad->reload_pressed) reload_player(g, p);
		if (wd->is_serial ? pad->fire_held : pad->fire_pressed) pg3d_sim_shoot(g, idx);
	}
	const float wl = pg_v3_len(wish);
	if (wl > 1.0f) wish = pg_v3_scale(wish, 1.0f / wl);
	const float spd = MOVE_SPEED * (wd->speed_mod > 0.2f ? wd->speed_mod : 1.0f);
	p->pos.x += wish.x * spd * dt;
	p->pos.z += wish.z * spd * dt;
	(void)resolve_walls(lv, &p->pos, PLAYER_HALF_W);

	p->vel.y -= GRAVITY * dt;
	const float gy = sample_ground_y(lv, p->pos.x, p->pos.y, p->pos.z, lv->min_y);
	p->pos.y += p->vel.y * dt;
	if (p->pos.y <= gy) { p->pos.y = gy; p->vel.y = 0.0f; p->grounded = true; }
	else p->grounded = false;

	if (wl > 0.1f && p->grounded) p->walk_phase += spd * dt * 1.4f;
	if (g->portal_active && lv->portal_valid && g->mode == PG3D_MODE_COOP)
		if (pg_v3_len(pg_v3_sub(p->pos, lv->portal_pos)) < 2.2f) pg3d_sim_enter_level(g, g->current_level + 1, true);
	check_ctf_flags(g, false, idx, p->team, p->pos);

	for (int i = 0; i < PG3D_MAX_BONUSES; i++) {
		Pg3dBonus *b = &g->bonuses[i];
		if (!b->active) continue;
		const float dx = p->pos.x - b->pos.x, dz = p->pos.z - b->pos.z;
		if (dx*dx + dz*dz < 1.8f * 1.8f && pg_absf(p->pos.y - b->pos.y) < 2.2f) {
			if (b->kind == PG3D_BONUS_HEALTH && p->health < p->max_health) {
				p->health++; pg3d_audio_play_sfx(g->sfx_life_bonus, 0.75f, 0.0f); b->active = false;
			} else if (b->kind == PG3D_BONUS_AMMO) {
				if (!wd->is_melee && p->backpack[p->cur_weapon] < wd->max_ammo) {
					p->backpack[p->cur_weapon] = pg_clampi(p->backpack[p->cur_weapon] + wd->clip_size, 0, wd->max_ammo);
					pg3d_audio_play_sfx(g->sfx_ammo_bonus, 0.75f, 0.0f); b->active = false;
				}
			} else if (b->kind == PG3D_BONUS_WEAPON && b->weapon_idx >= 0) {
				const int32_t wi = b->weapon_idx;
				p->owned[wi] = true; p->clip[wi] = g->assets->weapons[wi].clip_size;
				p->backpack[wi] = g->assets->weapons[wi].max_ammo; p->cur_weapon = wi;
				pg3d_audio_play_sfx(g->sfx_ammo_bonus, 0.8f, 0.0f); b->active = false;
			}
		}
	}
}

// Human-like helper: shortest signed angle diff in [-PI, PI]
static float angle_diff(float target, float cur)
{
	float d = target - cur;
	while (d > PG_PI) d -= 2.0f * PG_PI;
	while (d < -PG_PI) d += 2.0f * PG_PI;
	return d;
}

static float probe_clearance(const Pg3dLevel *lv, PgVec3 pos, float yaw, float max_d)
{
	const PgVec3 dir = lh_forward_flat(yaw);
	const PgVec3 low_o = pg_v3(pos.x, pos.y + 0.55f, pos.z);
	const PgVec3 high_o = pg_v3(pos.x, pos.y + 1.15f, pos.z);
	float dl = max_d, dh = max_d;
	(void)raycast_level(lv, low_o, dir, max_d, &dl);
	(void)raycast_level(lv, high_o, dir, max_d, &dh);
	return dl < dh ? dl : dh;
}

static PgVec3 clamp_to_level(const Pg3dLevel *lv, PgVec3 p)
{
	p.x = pg_clampf(p.x, lv->bounds.min_x + 1.2f, lv->bounds.max_x - 1.2f);
	p.z = pg_clampf(p.z, lv->bounds.min_z + 1.2f, lv->bounds.max_z - 1.2f);
	return p;
}

static PgVec3 pick_bot_waypoint(Pg3dGame *g, const Pg3dLevel *lv)
{
	if (lv->enemy_zone_count > 0 && (pg_rng_next(&g->rng) % 100) < 70) {
		const Pg3dZone *z = &lv->enemy_zones[pg_rng_next(&g->rng) % lv->enemy_zone_count];
		return clamp_to_level(lv, pg_v3(
			z->x + pg_rng_range(&g->rng, 0.5f, fmaxf(1.0f, z->w - 0.5f)),
			z->y,
			z->z + pg_rng_range(&g->rng, 0.5f, fmaxf(1.0f, z->d - 0.5f))));
	}
	return clamp_to_level(lv, pg_v3(
		pg_rng_range(&g->rng, lv->bounds.min_x + 2.0f, lv->bounds.max_x - 2.0f),
		lv->player_spawn.y,
		pg_rng_range(&g->rng, lv->bounds.min_z + 2.0f, lv->bounds.max_z - 2.0f)));
}

// 8-direction dual-height open-space escape probe: picks randomly among the clearest corridors!
static PgVec3 pick_escape_detour(Pg3dGame *g, const Pg3dLevel *lv, PgVec3 pos, float blocked_yaw, float flank_side)
{
	float c_yaw[8];
	float c_clr[8];
	for (int k = 0; k < 8; k++) {
		const float ang = blocked_yaw + (float)k * (PG_PI * 0.25f) + pg_rng_range(&g->rng, -0.14f, 0.14f);
		float clr = probe_clearance(lv, pos, ang, 12.0f);
		// Slightly discourage charging straight back into the blocked direction (k==0),
		// and slightly reward the bot's current flank side.
		if (k == 0) clr *= 0.35f;
		else if (flank_side > 0.0f && (k == 2 || k == 3)) clr *= 1.15f;
		else if (flank_side < 0.0f && (k == 5 || k == 6)) clr *= 1.15f;
		c_yaw[k] = ang;
		c_clr[k] = clr;
	}
	// Find top 3 clearest directions and pick one randomly so bots diverge instead of marching together.
	int top[3] = { 0, 1, 2 };
	for (int k = 0; k < 8; k++) {
		for (int s = 0; s < 3; s++) {
			if (c_clr[k] > c_clr[top[s]] && k != top[0] && k != top[1] && k != top[2]) {
				for (int m = 2; m > s; m--) top[m] = top[m - 1];
				top[s] = k;
				break;
			}
		}
	}
	const int chosen = top[pg_rng_next(&g->rng) % (c_clr[top[2]] > 2.5f ? 3 : (c_clr[top[1]] > 2.0f ? 2 : 1))];
	const float dist = pg_clampf(c_clr[chosen] * 0.65f, 2.2f, 8.5f);
	const PgVec3 dir = lh_forward_flat(c_yaw[chosen]);
	return clamp_to_level(lv, pg_v3(pos.x + dir.x * dist, pos.y, pos.z + dir.z * dist));
}

// Dual-height whisker steering with direction commitment (hysteresis) so bots glide cleanly around obstacles!
static float steer_around_obstacles(Pg3dGame *g, Pg3dBot *b, const Pg3dLevel *lv, float desired_yaw, float dt)
{
	const float clear_goal = probe_clearance(lv, b->pos, desired_yaw, 3.6f);
	if (b->avoid_timer > 0.0f) {
		b->avoid_timer -= dt;
		// Release detour commitment early once the goal path is genuinely wide open.
		if (clear_goal > 3.2f) {
			b->avoid_timer = 0.0f;
			return desired_yaw;
		}
		// Keep committed side while it still has breathing room (prevents left-right jitter/pinning!).
		if (probe_clearance(lv, b->pos, b->avoid_yaw, 2.4f) > 1.35f)
			return b->avoid_yaw;
	}
	if (clear_goal > 2.8f) return desired_yaw;

	static const float k_offs[8] = { 0.55f, -0.55f, 1.05f, -1.05f, 1.60f, -1.60f, 2.25f, -2.25f };
	float best_yaw = desired_yaw + b->flank_side * 1.55f;
	float best_score = -1.0f;
	for (int k = 0; k < 8; k++) {
		const float cand = desired_yaw + k_offs[k];
		const float clr = probe_clearance(lv, b->pos, cand, 6.0f);
		// Bias slightly toward smaller turns AND the bot's committed flank_side so bots split left/right around pillars.
		const float turn_pen = fabsf(k_offs[k]) * 0.45f;
		const float side_bonus = ((k_offs[k] * b->flank_side) > 0.0f) ? 0.55f : 0.0f;
		const float score = clr + side_bonus - turn_pen + pg_rng_range(&g->rng, 0.0f, 0.25f);
		if (score > best_score) {
			best_score = score;
			best_yaw = cand;
		}
	}
	b->avoid_yaw = best_yaw;
	b->avoid_timer = pg_rng_range(&g->rng, 0.55f, 1.05f);
	return best_yaw;
}

static void update_bots(Pg3dGame *g, float dt)
{
	if (g->mode == PG3D_MODE_COOP || g->bot_count <= 0) return;
	const Pg3dLevel *lv = &g->assets->active_level;
	for (int i = 0; i < PG3D_MAX_BOTS; i++) {
		Pg3dBot *b = &g->bots[i];
		if (!b->active) continue;
		if (b->hurt_flash > 0.0f) b->hurt_flash -= dt;
		if (b->fire_cd > 0.0f) b->fire_cd -= dt;
		if (b->dodge_cd > 0.0f) b->dodge_cd -= dt;
		if (b->swing_timer > 0.0f) b->swing_timer -= dt;
		if (b->detour_timer > 0.0f) b->detour_timer -= dt;
		if (b->reload_timer > 0.0f) {
			b->reload_timer -= dt;
			if (b->reload_timer <= 0.0f)
				b->ammo_left = g->assets->weapons[b->weapon_idx].clip_size > 0 ? g->assets->weapons[b->weapon_idx].clip_size : 12;
		}
		if (!b->alive) {
			b->respawn_timer -= dt;
			if (b->respawn_timer <= 0.0f) spawn_bot(g, i);
			continue;
		}

		// Periodically re-roll strategy/flank side/subtle path jitter so bots behave organically
		b->strategy_timer -= dt;
		if (b->strategy_timer <= 0.0f) {
			if ((pg_rng_next(&g->rng) % 100) < 40) {
				if (g->mode == PG3D_MODE_CTF)
					b->strategy = (i == 2 || i == 3) ? ((pg_rng_next(&g->rng) % 100) < 55 ? 3u : 0u) : (uint8_t)(pg_rng_next(&g->rng) % 3);
				else
					b->strategy = (uint8_t)(pg_rng_next(&g->rng) & 3);
			}
			if ((pg_rng_next(&g->rng) % 100) < 50) b->flank_side = -b->flank_side;
			b->strategy_timer = pg_rng_range(&g->rng, 5.5f, 12.0f);
		}
		b->wander_timer -= dt;
		if (b->wander_timer <= 0.0f) {
			b->wander_yaw = pg_rng_range(&g->rng, -0.26f, 0.26f);
			b->wander_timer = pg_rng_range(&g->rng, 1.0f, 2.8f);
		}

		// 1. Detect opposing players' crosshairs aimed at this bot!
		b->evading = false;
		PgVec3 dodge_vec = pg_v3(0, 0, 0);
		for (int p = 0; p < g->local_players; p++) {
			const Pg3dPlayer *pl = &g->players[p];
			if (!pl->alive) continue;
			if (g->mode == PG3D_MODE_CTF && pl->team == b->team) continue;
			const PgVec3 pe = pg_v3(pl->pos.x, pl->pos.y + PLAYER_EYE_Y, pl->pos.z);
			const PgVec3 be = pg_v3(b->pos.x, b->pos.y + 1.15f, b->pos.z);
			const PgVec3 to_b = pg_v3_sub(be, pe);
			const float d = pg_v3_len(to_b);
			if (d > 1.0f && d < 32.0f) {
				const PgVec3 pfwd = lh_forward(pl->yaw, pl->pitch);
				const float align = pg_v3_dot(pfwd, pg_v3_scale(to_b, 1.0f / d));
				if (align > 0.962f) { // Within ~15.8° of player's crosshair!
					float wt = d;
					if (!raycast_level(lv, pe, pg_v3_scale(to_b, 1.0f / d), d, &wt) || wt >= d - 0.8f) {
						b->evading = true;
						PgVec3 perp = lh_right_flat(pl->yaw);
						// Never dodge blindly into a wall! Flip direction if side clearance is tight.
						const float dodge_yaw = atan2f(perp.x * b->strafe_dir, perp.z * b->strafe_dir);
						if (probe_clearance(lv, b->pos, dodge_yaw, 1.8f) < 1.2f)
							b->strafe_dir = -b->strafe_dir;
						dodge_vec = pg_v3_scale(perp, b->strafe_dir);
						if (b->dodge_cd <= 0.0f) {
							if ((pg_rng_next(&g->rng) % 100) < 42) b->strafe_dir = -b->strafe_dir;
							if (b->grounded && (pg_rng_next(&g->rng) % 100) < 48) { b->vel.y = JUMP_SPEED * 0.9f; b->grounded = false; }
							b->dodge_cd = pg_rng_range(&g->rng, 0.7f, 1.4f);
						}
						break;
					}
				}
			}
		}

		// 2. Pick combat target (closest living enemy; prefer enemies with actual LOS!)
		bool has_tgt = false, tgt_has_los = false, tgt_is_bot = false;
		int32_t tgt_idx = -1;
		PgVec3 tgt = b->pos;
		float best_d = 34.0f;
		float best_score = 1e9f;
		const PgVec3 b_eye = pg_v3(b->pos.x, b->pos.y + PLAYER_EYE_Y, b->pos.z);

		for (int p = 0; p < g->local_players; p++) {
			if (!g->players[p].alive) continue;
			if (g->mode == PG3D_MODE_CTF && g->players[p].team == b->team) continue;
			const PgVec3 tp = g->players[p].pos;
			const float d = pg_v3_len(pg_v3_sub(tp, b->pos));
			if (d >= 34.0f) continue;
			const PgVec3 dir = pg_v3_norm(pg_v3_sub(pg_v3(tp.x, tp.y + 1.15f, tp.z), b_eye));
			float wt = d;
			const bool los = (!raycast_level(lv, b_eye, dir, d, &wt) || wt >= d - 0.7f);
			const float score = los ? d : (d + 16.0f);
			if (score < best_score) {
				best_score = score; best_d = d; tgt = tp; has_tgt = true; tgt_has_los = los; tgt_is_bot = false; tgt_idx = p;
			}
		}
		for (int o = 0; o < PG3D_MAX_BOTS; o++) {
			if (o == i || !g->bots[o].active || !g->bots[o].alive) continue;
			if (g->mode == PG3D_MODE_CTF && g->bots[o].team == b->team) continue;
			const PgVec3 tp = g->bots[o].pos;
			const float d = pg_v3_len(pg_v3_sub(tp, b->pos));
			if (d >= 34.0f) continue;
			const PgVec3 dir = pg_v3_norm(pg_v3_sub(pg_v3(tp.x, tp.y + 1.15f, tp.z), b_eye));
			float wt = d;
			const bool los = (!raycast_level(lv, b_eye, dir, d, &wt) || wt >= d - 0.7f);
			const float score = los ? d : (d + 16.0f);
			if (score < best_score) {
				best_score = score; best_d = d; tgt = tp; has_tgt = true; tgt_has_los = los; tgt_is_bot = true; tgt_idx = o;
			}
		}

		// 3. Choose navigation goal with strategy variety & HARD detour override when unstuck!
		PgVec3 goal = b->waypoint;
		bool has_goal = b->has_waypoint;
		if (b->detour_timer > 0.0f) {
			const float dx = b->detour_pos.x - b->pos.x, dz = b->detour_pos.z - b->pos.z;
			if (dx*dx + dz*dz < 2.25f) b->detour_timer = 0.0f;
			else { goal = b->detour_pos; has_goal = true; }
		}
		if (b->detour_timer <= 0.0f) {
			if (g->mode == PG3D_MODE_CTF) {
				const Pg3dFlag *ef = &g->flags[1 - b->team];
				const Pg3dFlag *ff = &g->flags[b->team];
				if (ef->state == PG3D_FLAG_CARRIED && ef->carrier_is_bot && ef->carrier_idx == i) {
					// Carrying enemy flag home: flankers take a slightly curved lane back to base!
					goal = ff->base_pos;
					if (b->strategy == 1) {
						const float fx = ff->base_pos.x - b->pos.x, fz = ff->base_pos.z - b->pos.z;
						const float fl = sqrtf(fx*fx + fz*fz);
						if (fl > 12.0f)
							goal = clamp_to_level(lv, pg_v3(b->pos.x + (fx * 0.5f) - (fz / fl) * 7.0f * b->flank_side,
								ff->base_pos.y, b->pos.z + (fz * 0.5f) + (fx / fl) * 7.0f * b->flank_side));
					}
					has_goal = true;
				} else if (ff->state != PG3D_FLAG_AT_BASE && (b->strategy == 3 || i < 2)) {
					goal = ff->pos; has_goal = true;
				} else if (b->strategy == 3 && ef->state == PG3D_FLAG_AT_BASE) {
					// Light defender: guards near base only while enemy flag is safe (pushes up otherwise!)
					const float dfx = b->waypoint.x - ff->base_pos.x, dfz = b->waypoint.z - ff->base_pos.z;
					if (has_tgt && tgt_has_los && best_d < 16.0f) {
						goal = tgt;
					} else if (!b->has_waypoint || dfx*dfx + dfz*dfz > 100.0f ||
						(b->waypoint.x - b->pos.x)*(b->waypoint.x - b->pos.x) + (b->waypoint.z - b->pos.z)*(b->waypoint.z - b->pos.z) < 3.5f) {
						const float a = pg_rng_range(&g->rng, -PG_PI, PG_PI);
						const float r = pg_rng_range(&g->rng, 3.0f, 9.0f);
						b->waypoint = clamp_to_level(lv, pg_v3(ff->base_pos.x + cosf(a) * r, ff->base_pos.y, ff->base_pos.z + sinf(a) * r));
						b->has_waypoint = true;
						goal = b->waypoint;
					} else {
						goal = b->waypoint;
					}
					has_goal = true;
				} else if (b->strategy == 1) {
					// Flanker: crisp 4.5m lateral curve toward enemy flag (fast, no huge detour away!)
					const float fx = ef->pos.x - b->pos.x, fz = ef->pos.z - b->pos.z;
					const float fl = sqrtf(fx*fx + fz*fz);
					if (fl > 12.0f)
						goal = clamp_to_level(lv, pg_v3(b->pos.x + fx * 0.65f - (fz / fl) * 4.5f * b->flank_side,
							ef->pos.y, b->pos.z + fz * 0.65f + (fx / fl) * 4.5f * b->flank_side));
					else
						goal = ef->pos;
					has_goal = true;
				} else {
					// Rusher & Skirmisher: actively sprint toward enemy flag while fighting along the way!
					goal = ef->pos; has_goal = true;
				}
			} else {
				// DM: mix direct pursuit, flanking, and independent zone roaming!
				const bool pursue = has_tgt && (tgt_has_los || b->strategy == 0 || (b->strategy == 1 && best_d < 20.0f));
				if (pursue) {
					goal = tgt;
					if (!tgt_has_los && b->strategy == 1) {
						const float fx = tgt.x - b->pos.x, fz = tgt.z - b->pos.z;
						const float fl = sqrtf(fx*fx + fz*fz);
						if (fl > 4.0f)
							goal = clamp_to_level(lv, pg_v3(tgt.x - (fz / fl) * 6.5f * b->flank_side,
								tgt.y, tgt.z + (fx / fl) * 6.5f * b->flank_side));
					}
					has_goal = true;
				} else {
					const float wx = b->waypoint.x - b->pos.x, wz = b->waypoint.z - b->pos.z;
					if (!b->has_waypoint || wx*wx + wz*wz < 4.5f) {
						b->waypoint = pick_bot_waypoint(g, lv);
						b->has_waypoint = true;
					}
					goal = b->waypoint; has_goal = true;
				}
			}
		}

		// 4. Tactical strafe/retreat/advance steering + committed dual-height obstacle avoidance
		b->strafe_timer -= dt;
		if (b->strafe_timer <= 0.0f) {
			b->strafe_dir = -b->strafe_dir;
			b->strafe_timer = pg_rng_range(&g->rng, 0.7f, 2.0f);
		}

		const Pg3dWeaponDef *wd = &g->assets->weapons[b->weapon_idx];
		const bool carrying_flag = (g->mode == PG3D_MODE_CTF &&
			g->flags[1 - b->team].state == PG3D_FLAG_CARRIED &&
			g->flags[1 - b->team].carrier_is_bot && g->flags[1 - b->team].carrier_idx == i);
		const float base_spd = ((b->evading || carrying_flag) ? 6.1f : 5.5f) * b->speed_scale * (wd->speed_mod > 0.35f ? fminf(1.08f, wd->speed_mod) : 1.0f);
		PgVec3 move = pg_v3(0, 0, 0);

		const bool combat_footwork = has_tgt && tgt_has_los && b->detour_timer <= 0.0f && !carrying_flag &&
			((g->mode != PG3D_MODE_CTF && best_d < 20.0f) || (g->mode == PG3D_MODE_CTF && best_d < 10.5f));
		if (combat_footwork) {
			const PgVec3 to_t = pg_v3_norm(pg_v3(tgt.x - b->pos.x, 0.0f, tgt.z - b->pos.z));
			PgVec3 side = pg_v3(-to_t.z * b->strafe_dir, 0.0f, to_t.x * b->strafe_dir);
			if (probe_clearance(lv, b->pos, atan2f(side.x, side.z), 1.8f) < 1.2f) {
				b->strafe_dir = -b->strafe_dir;
				side = pg_v3_scale(side, -1.0f);
			}
			const float ideal_hi = (b->strategy == 0) ? 7.0f : ((b->strategy == 2) ? 14.0f : 11.0f);
			const float ideal_lo = (b->strategy == 0) ? 2.8f : ((b->strategy == 2) ? 7.5f : 4.5f);
			float adv = (b->health <= (b->strategy == 0 ? 2 : 4)) ? -0.60f : (best_d > ideal_hi ? 0.65f : (best_d < ideal_lo ? -0.45f : 0.0f));
			move = pg_v3_add(pg_v3_scale(to_t, adv), pg_v3_scale(side, b->evading ? 1.15f : 0.85f));
		} else if (has_goal) {
			const float gx = goal.x - b->pos.x, gz = goal.z - b->pos.z;
			if (gx*gx + gz*gz > 0.25f) {
				const float base_yaw = atan2f(gx, gz) + (b->avoid_timer <= 0.0f ? b->wander_yaw * 0.45f : 0.0f);
				const float steer_yaw = steer_around_obstacles(g, b, lv, base_yaw, dt);
				move = lh_forward_flat(steer_yaw);
			}
		}
		if (b->evading)
			move = pg_v3_add(pg_v3_scale(move, 0.45f), pg_v3_scale(dodge_vec, 1.05f));

		// Soft separation so bots spread out instead of walking in a stacked blob/single-file line
		for (int o = 0; o < PG3D_MAX_BOTS; o++) {
			if (o == i || !g->bots[o].active || !g->bots[o].alive) continue;
			const float sx = b->pos.x - g->bots[o].pos.x, sz = b->pos.z - g->bots[o].pos.z;
			const float sd2 = sx*sx + sz*sz;
			if (sd2 > 0.001f && sd2 < 2.89f) { // < 1.7m
				const float sd = sqrtf(sd2);
				const float w = (1.7f - sd) * 0.65f;
				move.x += (sx / sd) * w;
				move.z += (sz / sd) * w;
			}
		}

		const float mlen = pg_v3_len(move);
		if (mlen > 0.05f) {
			move = pg_v3_scale(move, 1.0f / mlen);
			b->pos.x += move.x * base_spd * dt;
			b->pos.z += move.z * base_spd * dt;
			(void)resolve_walls(lv, &b->pos, PLAYER_HALF_W);
			b->walk_phase += base_spd * dt * 1.45f;
		}

		// Smooth human-like aim yaw rotation (faces target during LOS, else facing movement direction)
		const float aim_yaw = (has_tgt && tgt_has_los)
			? atan2f(tgt.x - b->pos.x, tgt.z - b->pos.z)
			: (mlen > 0.05f ? atan2f(move.x, move.z) : b->yaw);
		const float yd = angle_diff(aim_yaw, b->yaw);
		const float max_turn = (has_tgt && tgt_has_los ? 6.2f : 4.5f) * dt;
		b->yaw += pg_clampf(yd, -max_turn, max_turn);

		// Escalating anti-stuck recovery with real 8-direction detour override!
		b->stuck_timer += dt;
		if (b->stuck_timer >= 0.45f) {
			const float mx = b->pos.x - b->last_pos.x, mz = b->pos.z - b->last_pos.z;
			const bool intentionally_holding = combat_footwork && best_d < 10.0f;
			if (mx*mx + mz*mz < 0.22f && !intentionally_holding) {
				b->stuck_count++;
				b->flank_side = -b->flank_side;
				b->strafe_dir = -b->strafe_dir;
				b->avoid_timer = 0.0f;
				const float blocked_yaw = (mlen > 0.05f) ? atan2f(move.x, move.z) : b->yaw;
				b->detour_pos = pick_escape_detour(g, lv, b->pos, blocked_yaw, b->flank_side);
				b->detour_timer = (b->stuck_count >= 2)
					? pg_rng_range(&g->rng, 1.3f, 2.0f)
					: pg_rng_range(&g->rng, 0.85f, 1.35f);
				b->waypoint = pick_bot_waypoint(g, lv);
				b->has_waypoint = true;
				if (b->grounded) { b->vel.y = JUMP_SPEED * 0.90f; b->grounded = false; }
			} else if (mx*mx + mz*mz > 0.65f) {
				b->stuck_count = 0;
			}
			b->last_pos = b->pos;
			b->stuck_timer = 0.0f;
		}

		// Vertical gravity & real ground tracking
		b->vel.y -= GRAVITY * dt;
		const float gy = sample_ground_y(lv, b->pos.x, b->pos.y + 0.5f, b->pos.z, b->ground_y);
		b->pos.y += b->vel.y * dt;
		if (b->pos.y <= gy) { b->pos.y = gy; b->vel.y = 0.0f; b->grounded = true; }
		else b->grounded = false;
		b->ground_y = gy;

		check_ctf_flags(g, true, i, b->team, b->pos);

		// 5. Real weapon firing (respects clip, reload, fire rate, line-of-sight, and aim alignment!)
		if (has_tgt && tgt_has_los && b->reload_timer <= 0.0f && b->fire_cd <= 0.0f && fabsf(yd) < 0.35f) {
			if (best_d < 2.3f) {
				// Close-range melee strike!
				b->swing_timer = 0.22f;
				b->fire_cd = 0.60f;
				if (tgt_is_bot) damage_bot(g, tgt_idx, 2, true, i);
				else damage_player(g, tgt_idx, 2, true, i);
			} else if (best_d < 28.0f) {
				if (b->ammo_left <= 0) {
					b->reload_timer = wd->reload_len > 0.3f ? wd->reload_len : 1.2f;
				} else {
					b->ammo_left--;
					const float fr = wd->is_serial ? fmaxf(0.18f, wd->shoot_len * 1.4f) : fmaxf(0.45f, wd->shoot_len * 1.25f);
					b->fire_cd = fr + pg_rng_range(&g->rng, 0.05f, 0.22f);
					const PgVec3 te = pg_v3(tgt.x + pg_rng_range(&g->rng, -0.35f, 0.35f), tgt.y + 1.1f, tgt.z + pg_rng_range(&g->rng, -0.35f, 0.35f));
					const PgVec3 muzzle = pg_v3_add(b_eye, pg_v3_scale(lh_forward_flat(b->yaw), 0.55f));
					add_tracer(g, muzzle, te);
					const int hit_chance = (best_d < 10.0f) ? 62 : (best_d < 20.0f ? 42 : 26);
					if ((int)(pg_rng_next(&g->rng) % 100) < hit_chance) {
						const int32_t bdmg = (wd->damage >= 90) ? 2 : 1;
						if (tgt_is_bot) damage_bot(g, tgt_idx, bdmg, true, i);
						else damage_player(g, tgt_idx, bdmg, true, i);
					}
				}
			}
		}
	}
}

static void update_enemies(Pg3dGame *g, float dt)
{
	const Pg3dLevel *lv = &g->assets->active_level;
	for (int i = 0; i < PG3D_MAX_ENEMIES_LIVE; i++) {
		Pg3dEnemy *e = &g->enemies[i];
		if (!e->active) continue;
		const Pg3dEnemyDef *ed = &g->assets->enemies[e->type_idx];
		if (e->hit_flash > 0.0f) e->hit_flash -= dt;
		if (e->hit_cd > 0.0f) e->hit_cd -= dt;
		if (!e->alive) {
			e->death_timer -= dt;
			if (e->falling) e->pos.y -= 7.0f * dt;
			if (e->death_timer <= 0.0f) e->active = false;
			continue;
		}
		int32_t tgt = -1; float best_d = 1e9f;
		for (int p = 0; p < g->local_players; p++) {
			if (!g->players[p].alive) continue;
			const float d = pg_v3_len(pg_v3_sub(g->players[p].pos, e->pos));
			if (d < best_d) { best_d = d; tgt = p; }
		}
		if (tgt >= 0 && (e->aggro || best_d <= ed->detect_radius)) {
			e->aggro = true; e->target_player = tgt; e->speed = ed->attack_speed;
			const PgVec3 to = pg_v3_sub(g->players[tgt].pos, e->pos);
			const float dist = sqrtf(to.x * to.x + to.z * to.z);
			if (dist > 0.05f) e->yaw = atan2f(to.x, to.z);
			if (dist > ed->attack_dist * 0.65f) {
				const float step = e->speed * dt;
				e->pos.x += (to.x / dist) * step;
				e->pos.z += (to.z / dist) * step;
				(void)resolve_walls(lv, &e->pos, 0.40f);
				e->walk_phase += step * 2.2f;
			}
			if (dist <= ed->attack_dist && e->hit_cd <= 0.0f) {
				damage_player(g, tgt, ed->damage, false, -1);
				pg3d_audio_play_sfx(ed->sfx_bite, 0.65f, 0.0f);
				e->hit_cd = ed->time_to_hit;
			}
		} else {
			e->patrol_timer -= dt;
			if (e->patrol_timer <= 0.0f) {
				e->yaw = pg_rng_range(&g->rng, -PG_PI, PG_PI);
				e->patrol_dir = lh_forward_flat(e->yaw);
				e->patrol_timer = pg_rng_range(&g->rng, 1.5f, 4.0f);
			}
			const float step = ed->walk_speed * dt;
			e->pos.x += e->patrol_dir.x * step;
			e->pos.z += e->patrol_dir.z * step;
			if (resolve_walls(lv, &e->pos, 0.40f)) {
				e->yaw += PG_PI * 0.75f;
				e->patrol_dir = lh_forward_flat(e->yaw);
			}
			e->walk_phase += step * 1.8f;
		}
		// Cache ground Y probe so standing/slow enemies don't re-raycast every frame!
		const float gdx = e->pos.x - e->last_gx, gdz = e->pos.z - e->last_gz;
		if (gdx*gdx + gdz*gdz > 0.04f) {
			e->pos.y = sample_ground_y(lv, e->pos.x, e->pos.y, e->pos.z, e->pos.y);
			e->last_gx = e->pos.x; e->last_gz = e->pos.z;
		}
	}
}

void pg3d_sim_update(Pg3dGame *g, const PgPadState pads[PG_MAX_LOCAL_PLAYERS], float dt)
{
	g->sim_time += dt;
	g->menu_cam_angle += dt * 0.16f;
	if (g->event_timer > 0.0f) g->event_timer -= dt;
	const PgPadState *p0 = &pads[0];

	if (g->scene == PG3D_SCENE_MENU) {
		if (p0->dpad_up_pressed) g->menu_cursor = (g->menu_cursor + 4) % 5;
		if (p0->dpad_down_pressed) g->menu_cursor = (g->menu_cursor + 1) % 5;
		const int mdir = p0->dpad_right_pressed ? 1 : (p0->dpad_left_pressed ? -1 : 0);
		if (mdir != 0 && g->menu_cursor == 3)
			g->lang = (Pg3dLang)(((int)g->lang + mdir + PG3D_LANG_COUNT) % PG3D_LANG_COUNT);
		if (p0->a_pressed || p0->start_pressed) {
			if (g->menu_cursor == 0) { g->mode = PG3D_MODE_COOP; pg3d_sim_start_campaign(g, 0); }
			else if (g->menu_cursor == 1) { g->scene = PG3D_SCENE_LOBBY; g->lobby_cursor = 0; }
			else if (g->menu_cursor == 2) pg3d_audio_set_enabled(!pg3d_audio_is_enabled());
			else if (g->menu_cursor == 3) g->lang = (Pg3dLang)(((int)g->lang + 1) % PG3D_LANG_COUNT);
			else g->request_quit = true;
		}
		return;
	}
	if (g->scene == PG3D_SCENE_LOBBY) {
		for (int i = 0; i < PG_MAX_LOCAL_PLAYERS; i++) {
			g->pad_connected[i] = pads[i].connected;
			if (pads[i].connected && pads[i].a_pressed && g->local_players <= i) g->local_players = i + 1;
		}
		if (p0->dpad_up_pressed) g->lobby_cursor = (g->lobby_cursor + 7) % 8;
		if (p0->dpad_down_pressed) g->lobby_cursor = (g->lobby_cursor + 1) % 8;
		const int dir = p0->dpad_right_pressed ? 1 : (p0->dpad_left_pressed ? -1 : 0);
		if (dir != 0) {
			if (g->lobby_cursor == 0) g->local_players = pg_clampi(g->local_players + dir, 1, 4);
			else if (g->lobby_cursor == 1) g->current_level = (g->current_level + dir + g->assets->level_count) % g->assets->level_count;
			else if (g->lobby_cursor == 2) { g->mode = (Pg3dMode)(((int)g->mode + dir + 3) % 3); g->pvp_mode = (g->mode != PG3D_MODE_COOP); }
			else if (g->lobby_cursor == 3) {
				static const int32_t opts[4] = { 0, 4, 6, 8 };
				int cur = 0; for (int k = 0; k < 4; k++) if (opts[k] == g->bot_count) cur = k;
				g->bot_count = opts[(cur + dir + 4) % 4];
			}
			else if (g->lobby_cursor == 4) g->unlock_all_weapons = !g->unlock_all_weapons;
			else if (g->lobby_cursor == 5) g->sensitivity = (g->sensitivity < 0.85f) ? 1.0f : (g->sensitivity > 1.2f ? 0.7f : 1.45f);
			else if (g->lobby_cursor == 6) g->lang = (Pg3dLang)(((int)g->lang + dir + PG3D_LANG_COUNT) % PG3D_LANG_COUNT);
		}
		if (p0->start_pressed || (p0->a_pressed && g->lobby_cursor == 7)) pg3d_sim_start_campaign(g, g->current_level);
		else if (p0->b_pressed || p0->back_pressed) g->scene = PG3D_SCENE_MENU;
		return;
	}
	if (g->scene == PG3D_SCENE_LOADING) {
		g->loading_timer -= dt;
		if ((g->loading_timer <= 0.0f || p0->a_pressed || p0->start_pressed) && g->assets->active_level.loaded) {
			grid_rebuild(&g->assets->active_level);
			for (int i = 0; i < PG_MAX_LOCAL_PLAYERS; i++)
				spawn_player_at_level(g, i, g->dead_zombies == 0 && g->all_levels_completed > 0);
			init_flags(g);
			for (int b = 0; b < PG3D_MAX_BOTS; b++) spawn_bot(g, b);
			pg3d_audio_set_music(g->assets->active_level.music_id, 0.34f);
			g->scene = PG3D_SCENE_PLAYING;
		}
		return;
	}
	if (g->scene == PG3D_SCENE_PAUSED) {
		if (p0->dpad_up_pressed) g->pause_cursor = (g->pause_cursor + 4) % 5;
		if (p0->dpad_down_pressed) g->pause_cursor = (g->pause_cursor + 1) % 5;
		const int pdir = p0->dpad_right_pressed ? 1 : (p0->dpad_left_pressed ? -1 : 0);
		if (pdir != 0 && g->pause_cursor == 2)
			g->lang = (Pg3dLang)(((int)g->lang + pdir + PG3D_LANG_COUNT) % PG3D_LANG_COUNT);
		if (p0->start_pressed || p0->b_pressed) { g->scene = PG3D_SCENE_PLAYING; return; }
		if (p0->a_pressed) {
			if (g->pause_cursor == 0) g->scene = PG3D_SCENE_PLAYING;
			else if (g->pause_cursor == 1) pg3d_audio_set_enabled(!pg3d_audio_is_enabled());
			else if (g->pause_cursor == 2) g->lang = (Pg3dLang)(((int)g->lang + 1) % PG3D_LANG_COUNT);
			else if (g->pause_cursor == 3) pg3d_sim_start_campaign(g, g->current_level);
			else { g->scene = PG3D_SCENE_MENU; pg3d_audio_set_music(g->sfx_menu_music, 0.36f); }
		}
		return;
	}
	if (g->scene == PG3D_SCENE_GAMEOVER || g->scene == PG3D_SCENE_RESULTS) {
		if (p0->a_pressed || p0->start_pressed) pg3d_sim_start_campaign(g, g->mode == PG3D_MODE_COOP ? 0 : g->current_level);
		else if (p0->b_pressed || p0->back_pressed) { g->scene = PG3D_SCENE_MENU; pg3d_audio_set_music(g->sfx_menu_music, 0.36f); }
		return;
	}

	// Active gameplay
	for (int i = 0; i < g->local_players; i++) {
		if (pads[i].connected && pads[i].start_pressed) {
			g->scene = PG3D_SCENE_PAUSED; g->paused_by = i; g->pause_cursor = 0;
			pg_input_clear_rumble(); return;
		}
	}
	for (int i = 0; i < g->local_players; i++) update_player(g, i, pads, dt);

	if (g->mode == PG3D_MODE_COOP) {
		bool any_alive = false;
		for (int i = 0; i < g->local_players; i++) if (g->players[i].alive) any_alive = true;
		if (!any_alive) { g->scene = PG3D_SCENE_GAMEOVER; pg3d_audio_set_music(g->sfx_menu_music, 0.36f); pg_input_clear_rumble(); return; }
		const int32_t target_kills = pg3d_enemies_to_kill(g);
		if (g->dead_zombies >= target_kills) g->portal_active = true;
		if (g->dead_zombies + g->live_zombies < target_kills) {
			g->spawn_timer -= dt;
			if (g->spawn_timer <= 0.0f) {
				int32_t add = PG3D_ZOMBIES_IN_WAVE;
				const int32_t cap_live = PG3D_MAX_ENEMIES_LIVE - g->live_zombies;
				const int32_t cap_rem = target_kills - (g->dead_zombies + g->live_zombies);
				if (add > cap_live) add = cap_live;
				if (add > cap_rem) add = cap_rem;
				for (int32_t k = 0; k < add; k++) spawn_enemy(g);
				g->spawn_timer = g->spawn_interval;
			}
		}
		update_enemies(g, dt);
	} else {
		update_bots(g, dt);
		// Sync carried flags & auto-return dropped flags
		if (g->mode == PG3D_MODE_CTF) {
			for (int f = 0; f < 2; f++) {
				Pg3dFlag *fl = &g->flags[f];
				if (fl->state == PG3D_FLAG_CARRIED) {
					fl->pos = fl->carrier_is_bot ? g->bots[fl->carrier_idx].pos : g->players[fl->carrier_idx].pos;
				} else if (fl->state == PG3D_FLAG_DROPPED) {
					fl->return_timer -= dt;
					if (fl->return_timer <= 0.0f) { fl->state = PG3D_FLAG_AT_BASE; fl->pos = fl->base_pos; }
				}
			}
		}
		g->match_timer -= dt;
		if (g->match_timer <= 0.0f) {
			g->winner_team = (g->team_score[0] > g->team_score[1]) ? 0 : (g->team_score[1] > g->team_score[0] ? 1 : -1);
			g->scene = PG3D_SCENE_RESULTS;
		}
	}

	g->bonus_timer -= dt;
	if (g->bonus_timer <= 0.0f) { spawn_bonus(g, false); g->bonus_timer = 10.0f; }
	g->weapon_bonus_timer -= dt;
	if (g->weapon_bonus_timer <= 0.0f) { spawn_bonus(g, true); g->weapon_bonus_timer = 30.0f; }
	for (int i = 0; i < PG3D_MAX_BONUSES; i++) if (g->bonuses[i].active) g->bonuses[i].spin += dt * 2.2f;
	for (int i = 0; i < PG3D_MAX_TRACERS; i++) if (g->tracers[i].active) { g->tracers[i].timer -= dt; if (g->tracers[i].timer <= 0.0f) g->tracers[i].active = false; }
}
