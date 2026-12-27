#include "src/pg3d_render.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "engine/filesystem/pg_io.h"
#include "game/multiplayer/pg_multiplayer.h"
#include "pixelgun360_shaders.h"
#include "src/pg3d_anim.h"
#include "src/pg3d_audio.h"
#include "src/pg3d_font.h"
#include "src/pg3d_loc.h"
#include "xsdk/gpu.h"
#include "xsdk/kernel.h"
#include "xsdk/present.h"
#include "xsdk/shader.h"
#include "xsdk/splash.h"
#include "xsdk/text.h"
#include "xsdk/texture.h"

enum {
	PG3D_SWAP_BUFFERS = 3,
	PG3D_SWAP_INTERVAL = 2,
	PG3D_BEGIN_TIMEOUT_MS = 5000,
	PG3D_FENCE_TIMEOUT_MS = 2000,

	PG3D_DYN_MAX_VERTS = 4096,
	PG3D_DYN_MAX_INDICES = 6144,
	PG3D_HUD_COL_MAX_QUADS = 128,
	PG3D_FONT_MAX_QUADS = 8192,
	PG3D_UI_TEX_MAX_QUADS = 128,
	PG3D_MAX_TEXT_ITEMS = 128,
};

static const XsdkVertexElement k_world_layout[] = {
	{ .usage = XSDK_USAGE_POSITION, .format = XSDK_VERTEX_FLOAT3, .offset_bytes = 0 },
	{ .usage = XSDK_USAGE_COLOR,    .format = XSDK_VERTEX_FLOAT4, .offset_bytes = 12 },
	{ .usage = XSDK_USAGE_TEXCOORD, .format = XSDK_VERTEX_FLOAT2, .offset_bytes = 28 },
};

static const XsdkVertexElement k_level_layout[] = {
	{ .usage = XSDK_USAGE_POSITION, .usage_index = 0, .format = XSDK_VERTEX_FLOAT3, .offset_bytes = 0 },
	{ .usage = XSDK_USAGE_COLOR,    .usage_index = 0, .format = XSDK_VERTEX_FLOAT4, .offset_bytes = 12 },
	{ .usage = XSDK_USAGE_TEXCOORD, .usage_index = 0, .format = XSDK_VERTEX_FLOAT2, .offset_bytes = 28 },
	{ .usage = XSDK_USAGE_TEXCOORD, .usage_index = 1, .format = XSDK_VERTEX_FLOAT2, .offset_bytes = 36 },
};

static const XsdkVertexElement k_hud_layout[] = {
	{ .usage = XSDK_USAGE_POSITION, .format = XSDK_VERTEX_FLOAT3, .offset_bytes = 0 },
	{ .usage = XSDK_USAGE_COLOR,    .format = XSDK_VERTEX_FLOAT4, .offset_bytes = 12 },
};

typedef struct { float x, y, z, r, g, b, a; } HudColVert;
typedef struct { float x, y, w, h; uint32_t argb; } HudColQuad;
typedef struct { int32_t tex_idx; float x, y, w, h, u0, v0, u1, v1; uint32_t argb; PgViewport clip; } UiTexQuad;
typedef struct { int32_t x, y; uint32_t scale, argb; PgViewport clip; char text[160]; } HudTextItem;

typedef struct {
	uint32_t tex_idx;
	int32_t lm_idx;
	uint32_t v_off, i_off, v_bytes, i_count;
} GpuBatch;

typedef struct {
	uint32_t batch_count;
	GpuBatch batches[8];
} GpuPart;

typedef struct {
	XsdkTexture tex[4];
	uint32_t tex_count;
	uint32_t part_count;
	GpuPart parts[PG3D_MAX_PARTS];
} GpuRig;

typedef struct { PgVec3 bmin, bmax, center, size; } MeshBounds;

typedef struct {
	volatile uint32_t *mem;
	uint32_t dyn_v_off, dyn_i_off;
	uint32_t hcol_v_off, hcol_i_off;
	uint32_t uitex_v_off, uitex_i_off;
	uint32_t font_v_off, font_i_off;
	uint32_t fence;
	bool fence_valid;
} FrameSlot;

static struct {
	bool open, present_open, text_open;
	uint32_t width, height, frame_num;

	XsdkShader world_vs, world_ps;
	XsdkShader level_vs, level_ps;
	XsdkShader hud_vs, hud_ps;
	XsdkShader uitex_vs, uitex_ps;
	XsdkSamplerState samp_wrap, samp_clamp;
	XsdkDepthStencilState depth_on, depth_off;
	XsdkBlendState blend_off, blend_alpha;
	XsdkRasterState cull_none;

	volatile uint32_t *core_tex_mem;
	volatile uint32_t *core_geo_mem;
	XsdkTexture white_tex;
	XsdkTexture ui_tex[PG3D_MAX_UI_TEX];
	XsdkTexture skin_tex[PG3D_MAX_SKINS];
	XsdkTexture wpn_tex[PG3D_MAX_WEAPONS][4];
	uint32_t wpn_tex_count[PG3D_MAX_WEAPONS];
	GpuBatch wpn_batches[PG3D_MAX_WEAPONS][16];
	uint32_t wpn_batch_count[PG3D_MAX_WEAPONS];
	MeshBounds wpn_bounds[PG3D_MAX_WEAPONS];

	GpuRig enm_rig[PG3D_MAX_ENEMY_TYPES];
	GpuRig player_rig;

	volatile uint32_t *lvl_tex_mem;
	volatile uint32_t *lvl_geo_mem;
	XsdkTexture *lvl_tex;
	uint32_t lvl_tex_count;
	XsdkTexture *lvl_lm;
	uint32_t lvl_lm_count;
	GpuBatch *lvl_batches;
	uint32_t lvl_batch_count;

	FrameSlot slots[PG3D_SWAP_BUFFERS];
	const Pg3dAssets *assets;
} s_r;

static Pg3dVertex s_dyn_v[PG3D_DYN_MAX_VERTS];
static uint16_t s_dyn_i[PG3D_DYN_MAX_INDICES];
static HudColQuad s_hcol_q[PG3D_HUD_COL_MAX_QUADS];
static uint32_t s_hcol_count;
static HudColVert s_hcol_v[PG3D_HUD_COL_MAX_QUADS * 4];
static uint16_t s_hcol_i[PG3D_HUD_COL_MAX_QUADS * 6];
static UiTexQuad s_ui_q[PG3D_UI_TEX_MAX_QUADS];
static uint32_t s_ui_count;
static Pg3dVertex s_ui_v[PG3D_UI_TEX_MAX_QUADS * 4];
static uint16_t s_ui_i[PG3D_UI_TEX_MAX_QUADS * 6];
static HudTextItem s_txt[PG3D_MAX_TEXT_ITEMS];
static uint32_t s_txt_count;
static HudColVert s_font_v[PG3D_FONT_MAX_QUADS * 4];
static uint16_t s_font_i[PG3D_FONT_MAX_QUADS * 6];
static uint32_t s_txt_i_start[PG3D_MAX_TEXT_ITEMS];
static uint32_t s_txt_i_count[PG3D_MAX_TEXT_ITEMS];
static PgMat4 s_enm_pose[PG3D_MAX_ENEMIES_LIVE][PG3D_MAX_PARTS];
static bool s_enm_pose_valid[PG3D_MAX_ENEMIES_LIVE];
static const XsdkTexture *s_last_tex0;

static uint32_t align_up(uint32_t v, uint32_t a) { return (v + a - 1u) & ~(a - 1u); }

static void write_gpu_words(volatile uint32_t *dst, const void *src, uint32_t size_bytes)
{
	const uint32_t words = size_bytes / 4u;
	const uint8_t *p = (const uint8_t *)src;
	for (uint32_t i = 0; i < words; i++) {
		uint32_t w;
		memcpy(&w, p + i * 4u, 4);
		dst[i] = w;
	}
	if ((size_bytes & 3u) != 0) {
		uint32_t tail = 0;
		memcpy(&tail, p + words * 4u, size_bytes & 3u);
		dst[words] = tail;
	}
	xsdk_gpu_invalidate(xsdk_gpu_address(dst), size_bytes);
}

static MeshBounds compute_bounds(const Pg3dBatch *batches, uint32_t count)
{
	MeshBounds b;
	b.bmin = pg_v3(1e9f, 1e9f, 1e9f);
	b.bmax = pg_v3(-1e9f, -1e9f, -1e9f);
	bool any = false;
	for (uint32_t bi = 0; bi < count; bi++) {
		for (uint32_t vi = 0; vi < batches[bi].vert_count; vi++) {
			const Pg3dVertex *v = &batches[bi].verts[vi];
			if (v->x < b.bmin.x) b.bmin.x = v->x;
			if (v->y < b.bmin.y) b.bmin.y = v->y;
			if (v->z < b.bmin.z) b.bmin.z = v->z;
			if (v->x > b.bmax.x) b.bmax.x = v->x;
			if (v->y > b.bmax.y) b.bmax.y = v->y;
			if (v->z > b.bmax.z) b.bmax.z = v->z;
			any = true;
		}
	}
	if (!any) { b.bmin = pg_v3(0,0,0); b.bmax = pg_v3(1,1,1); }
	b.size = pg_v3_sub(b.bmax, b.bmin);
	b.center = pg_v3_scale(pg_v3_add(b.bmin, b.bmax), 0.5f);
	return b;
}

static void tex_pool_reserve(uint32_t *cursor, XsdkTexture *out, uint32_t w, uint32_t h)
{
	if (w < 1) w = 1;
	if (h < 1) h = 1;
	xsdk_texture_init(out, XSDK_FORMAT_A8R8G8B8, w, h, 1, true);
	*cursor = align_up(*cursor, 4096u) + out->size_bytes;
}

static void tex_pool_commit(volatile uint32_t *base, uint32_t *cursor, XsdkTexture *tex, const uint32_t *argb)
{
	*cursor = align_up(*cursor, 4096u);
	xsdk_texture_attach(tex, base + (*cursor / 4u));
	xsdk_texture_upload(tex, 0, argb, tex->width * 4u);
	xsdk_gpu_invalidate(tex->address, tex->size_bytes);
	*cursor += tex->size_bytes;
}

static uint32_t rig_geo_bytes(const Pg3dRig *r)
{
	uint32_t n = 0;
	for (uint32_t p = 0; p < r->part_count && p < PG3D_MAX_PARTS; p++) {
		for (uint32_t b = 0; b < r->parts[p].batch_count && b < 8; b++) {
			n += align_up(r->parts[p].batches[b].vert_count * (uint32_t)sizeof(Pg3dVertex), 64u);
			n += align_up(r->parts[p].batches[b].index_count * (uint32_t)sizeof(uint16_t), 64u);
		}
	}
	return n;
}

static void geo_pool_commit_batches(volatile uint32_t *base, uint32_t *cursor,
	const Pg3dBatch *src, uint32_t count, GpuBatch *dst, uint32_t max_dst)
{
	const uint32_t n = (count < max_dst) ? count : max_dst;
	for (uint32_t i = 0; i < n; i++) {
		const uint32_t vb = src[i].vert_count * (uint32_t)sizeof(Pg3dVertex);
		const uint32_t ib = src[i].index_count * (uint32_t)sizeof(uint16_t);
		dst[i].tex_idx = src[i].tex_idx;
		dst[i].lm_idx = -1;
		dst[i].v_bytes = vb;
		dst[i].i_count = src[i].index_count;
		*cursor = align_up(*cursor, 64u);
		dst[i].v_off = *cursor;
		if (vb > 0) write_gpu_words(base + (*cursor / 4u), src[i].verts, vb);
		*cursor += align_up(vb, 64u);
		dst[i].i_off = *cursor;
		if (ib > 0) write_gpu_words(base + (*cursor / 4u), src[i].indices, ib);
		*cursor += align_up(ib, 64u);
	}
}

static void commit_rig_geo(volatile uint32_t *base, uint32_t *cursor, const Pg3dRig *src, GpuRig *dst)
{
	dst->part_count = src->part_count < PG3D_MAX_PARTS ? src->part_count : PG3D_MAX_PARTS;
	for (uint32_t p = 0; p < dst->part_count; p++) {
		dst->parts[p].batch_count = src->parts[p].batch_count < 8 ? src->parts[p].batch_count : 8;
		geo_pool_commit_batches(base, cursor, src->parts[p].batches,
			src->parts[p].batch_count, dst->parts[p].batches, 8);
	}
}

static bool upload_core_assets(const Pg3dAssets *a)
{
	uint32_t tex_bytes = 0;
	static uint32_t white_px[16] = {
		0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu,
		0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu,
		0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu,
		0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu,
	};
	tex_pool_reserve(&tex_bytes, &s_r.white_tex, 4, 4);
	for (uint32_t i = 0; i < a->ui_count; i++)
		tex_pool_reserve(&tex_bytes, &s_r.ui_tex[i], a->ui[i].tex.width, a->ui[i].tex.height);
	for (uint32_t i = 0; i < a->skin_count; i++)
		tex_pool_reserve(&tex_bytes, &s_r.skin_tex[i], a->skins[i].tex.width, a->skins[i].tex.height);
	for (uint32_t i = 0; i < a->weapon_count; i++) {
		s_r.wpn_tex_count[i] = a->weapons[i].tex_count < 4 ? a->weapons[i].tex_count : 4;
		for (uint32_t t = 0; t < s_r.wpn_tex_count[i]; t++)
			tex_pool_reserve(&tex_bytes, &s_r.wpn_tex[i][t],
				a->weapons[i].textures[t].width, a->weapons[i].textures[t].height);
	}
	for (uint32_t i = 0; i < a->enemy_count; i++) {
		s_r.enm_rig[i].tex_count = a->enemies[i].rig.tex_count < 4 ? a->enemies[i].rig.tex_count : 4;
		for (uint32_t t = 0; t < s_r.enm_rig[i].tex_count; t++)
			tex_pool_reserve(&tex_bytes, &s_r.enm_rig[i].tex[t],
				a->enemies[i].rig.textures[t].width, a->enemies[i].rig.textures[t].height);
	}
	s_r.player_rig.tex_count = a->player_rig.tex_count < 4 ? a->player_rig.tex_count : 4;
	for (uint32_t t = 0; t < s_r.player_rig.tex_count; t++)
		tex_pool_reserve(&tex_bytes, &s_r.player_rig.tex[t],
			a->player_rig.textures[t].width, a->player_rig.textures[t].height);

	s_r.core_tex_mem = xsdk_gpu_alloc(tex_bytes + 4096u);
	if (!s_r.core_tex_mem) return false;
	uint32_t tc = 0;
	tex_pool_commit(s_r.core_tex_mem, &tc, &s_r.white_tex, white_px);
	for (uint32_t i = 0; i < a->ui_count; i++)
		tex_pool_commit(s_r.core_tex_mem, &tc, &s_r.ui_tex[i], a->ui[i].tex.argb);
	for (uint32_t i = 0; i < a->skin_count; i++)
		tex_pool_commit(s_r.core_tex_mem, &tc, &s_r.skin_tex[i], a->skins[i].tex.argb);
	for (uint32_t i = 0; i < a->weapon_count; i++)
		for (uint32_t t = 0; t < s_r.wpn_tex_count[i]; t++)
			tex_pool_commit(s_r.core_tex_mem, &tc, &s_r.wpn_tex[i][t], a->weapons[i].textures[t].argb);
	for (uint32_t i = 0; i < a->enemy_count; i++)
		for (uint32_t t = 0; t < s_r.enm_rig[i].tex_count; t++)
			tex_pool_commit(s_r.core_tex_mem, &tc, &s_r.enm_rig[i].tex[t], a->enemies[i].rig.textures[t].argb);
	for (uint32_t t = 0; t < s_r.player_rig.tex_count; t++)
		tex_pool_commit(s_r.core_tex_mem, &tc, &s_r.player_rig.tex[t], a->player_rig.textures[t].argb);

	uint32_t geo_bytes = rig_geo_bytes(&a->player_rig);
	for (uint32_t i = 0; i < a->weapon_count; i++) {
		for (uint32_t b = 0; b < a->weapons[i].batch_count && b < 16; b++) {
			geo_bytes += align_up(a->weapons[i].batches[b].vert_count * (uint32_t)sizeof(Pg3dVertex), 64u);
			geo_bytes += align_up(a->weapons[i].batches[b].index_count * (uint32_t)sizeof(uint16_t), 64u);
		}
	}
	for (uint32_t i = 0; i < a->enemy_count; i++) geo_bytes += rig_geo_bytes(&a->enemies[i].rig);

	s_r.core_geo_mem = xsdk_gpu_alloc(geo_bytes + 4096u);
	if (!s_r.core_geo_mem) return false;
	uint32_t gc = 0;
	for (uint32_t i = 0; i < a->weapon_count; i++) {
		s_r.wpn_batch_count[i] = a->weapons[i].batch_count < 16 ? a->weapons[i].batch_count : 16;
		geo_pool_commit_batches(s_r.core_geo_mem, &gc, a->weapons[i].batches,
			a->weapons[i].batch_count, s_r.wpn_batches[i], 16);
		s_r.wpn_bounds[i] = compute_bounds(a->weapons[i].batches, a->weapons[i].batch_count);
	}
	for (uint32_t i = 0; i < a->enemy_count; i++)
		commit_rig_geo(s_r.core_geo_mem, &gc, &a->enemies[i].rig, &s_r.enm_rig[i]);
	commit_rig_geo(s_r.core_geo_mem, &gc, &a->player_rig, &s_r.player_rig);

	pg_log("rx: core GPU ready (tex=%u KB, geo=%u KB, %u weapons, %u animated enemies + player_rig)",
		(unsigned)(tc / 1024u), (unsigned)(gc / 1024u), (unsigned)a->weapon_count, (unsigned)a->enemy_count);
	return true;
}

static void free_level_gpu(void)
{
	if (s_r.open) xsdk_gpu_wait(xsdk_gpu_fence(), PG3D_FENCE_TIMEOUT_MS);
	if (s_r.lvl_tex_mem) { xsdk_gpu_free(s_r.lvl_tex_mem); s_r.lvl_tex_mem = NULL; }
	if (s_r.lvl_geo_mem) { xsdk_gpu_free(s_r.lvl_geo_mem); s_r.lvl_geo_mem = NULL; }
	free(s_r.lvl_tex); s_r.lvl_tex = NULL; s_r.lvl_tex_count = 0;
	free(s_r.lvl_lm); s_r.lvl_lm = NULL; s_r.lvl_lm_count = 0;
	free(s_r.lvl_batches); s_r.lvl_batches = NULL; s_r.lvl_batch_count = 0;
}

bool pg3d_render_upload_level(const Pg3dAssets *assets)
{
	free_level_gpu();
	const Pg3dLevel *lv = &assets->active_level;
	if (!lv->loaded) return false;

	s_r.lvl_tex_count = lv->tex_count;
	s_r.lvl_lm_count = lv->lm_count;
	s_r.lvl_batch_count = lv->batch_count;
	s_r.lvl_tex = lv->tex_count ? (XsdkTexture *)calloc(lv->tex_count, sizeof(XsdkTexture)) : NULL;
	s_r.lvl_lm = lv->lm_count ? (XsdkTexture *)calloc(lv->lm_count, sizeof(XsdkTexture)) : NULL;
	s_r.lvl_batches = lv->batch_count ? (GpuBatch *)calloc(lv->batch_count, sizeof(GpuBatch)) : NULL;

	uint32_t tex_bytes = 0;
	for (uint32_t i = 0; i < lv->tex_count; i++)
		tex_pool_reserve(&tex_bytes, &s_r.lvl_tex[i], lv->textures[i].width, lv->textures[i].height);
	for (uint32_t i = 0; i < lv->lm_count; i++)
		tex_pool_reserve(&tex_bytes, &s_r.lvl_lm[i], lv->lightmaps[i].width, lv->lightmaps[i].height);

	s_r.lvl_tex_mem = xsdk_gpu_alloc(tex_bytes + 4096u);
	if (!s_r.lvl_tex_mem) return false;
	uint32_t tc = 0;
	for (uint32_t i = 0; i < lv->tex_count; i++)
		tex_pool_commit(s_r.lvl_tex_mem, &tc, &s_r.lvl_tex[i], lv->textures[i].argb);
	for (uint32_t i = 0; i < lv->lm_count; i++)
		tex_pool_commit(s_r.lvl_tex_mem, &tc, &s_r.lvl_lm[i], lv->lightmaps[i].argb);

	uint32_t geo_bytes = 0;
	for (uint32_t i = 0; i < lv->batch_count; i++) {
		geo_bytes += align_up(lv->batches[i].vert_count * (uint32_t)sizeof(Pg3dLevelVertex), 64u);
		geo_bytes += align_up(lv->batches[i].index_count * (uint32_t)sizeof(uint16_t), 64u);
	}
	s_r.lvl_geo_mem = xsdk_gpu_alloc(geo_bytes + 4096u);
	if (!s_r.lvl_geo_mem) return false;
	uint32_t gc = 0;
	for (uint32_t i = 0; i < lv->batch_count; i++) {
		const Pg3dLevelBatch *src = &lv->batches[i];
		GpuBatch *dst = &s_r.lvl_batches[i];
		const uint32_t vb = src->vert_count * (uint32_t)sizeof(Pg3dLevelVertex);
		const uint32_t ib = src->index_count * (uint32_t)sizeof(uint16_t);
		dst->tex_idx = src->tex_idx;
		dst->lm_idx = src->lm_idx;
		dst->v_bytes = vb;
		dst->i_count = src->index_count;
		gc = align_up(gc, 64u); dst->v_off = gc;
		if (vb > 0) write_gpu_words(s_r.lvl_geo_mem + (gc / 4u), src->verts, vb);
		gc += align_up(vb, 64u); dst->i_off = gc;
		if (ib > 0) write_gpu_words(s_r.lvl_geo_mem + (gc / 4u), src->indices, ib);
		gc += align_up(ib, 64u);
	}
	pg_log("rx: level %s GPU ready (tex=%u KB, %u lm, geo=%u KB, %u batches)",
		lv->name, (unsigned)(tc / 1024u), (unsigned)lv->lm_count, (unsigned)(gc / 1024u), (unsigned)lv->batch_count);
	return true;
}

bool pg3d_render_init(const Pg3dAssets *assets)
{
	memset(&s_r, 0, sizeof(s_r));
	s_r.assets = assets;
	xsdk_splash_show(900);
	if (!NT_SUCCESS(xsdk_gpu_open())) return false;
	s_r.open = true;

	NTSTATUS st = xsdk_shader_load(&s_r.world_vs, world_vert.container, world_vert.container_bytes);
	if (NT_SUCCESS(st)) st = xsdk_shader_load(&s_r.world_ps, world_frag.container, world_frag.container_bytes);
	if (NT_SUCCESS(st)) st = xsdk_shader_set_vertex_layout(&s_r.world_vs, k_world_layout, 3, (const uint32_t[]){ sizeof(Pg3dVertex) });
	if (NT_SUCCESS(st)) st = xsdk_shader_load(&s_r.level_vs, level_vert.container, level_vert.container_bytes);
	if (NT_SUCCESS(st)) st = xsdk_shader_load(&s_r.level_ps, level_frag.container, level_frag.container_bytes);
	if (NT_SUCCESS(st)) st = xsdk_shader_set_vertex_layout(&s_r.level_vs, k_level_layout, 4, (const uint32_t[]){ sizeof(Pg3dLevelVertex) });
	if (NT_SUCCESS(st)) st = xsdk_shader_load(&s_r.hud_vs, hud_vert.container, hud_vert.container_bytes);
	if (NT_SUCCESS(st)) st = xsdk_shader_load(&s_r.hud_ps, hud_frag.container, hud_frag.container_bytes);
	if (NT_SUCCESS(st)) st = xsdk_shader_set_vertex_layout(&s_r.hud_vs, k_hud_layout, 2, (const uint32_t[]){ sizeof(HudColVert) });
	if (NT_SUCCESS(st)) st = xsdk_shader_load(&s_r.uitex_vs, ui_tex_vert.container, ui_tex_vert.container_bytes);
	if (NT_SUCCESS(st)) st = xsdk_shader_load(&s_r.uitex_ps, ui_tex_frag.container, ui_tex_frag.container_bytes);
	if (NT_SUCCESS(st)) st = xsdk_shader_set_vertex_layout(&s_r.uitex_vs, k_world_layout, 3, (const uint32_t[]){ sizeof(Pg3dVertex) });
	if (!NT_SUCCESS(st)) {
		pg_log("rx: FATAL shader load/layout failed: 0x%08X", (unsigned)st);
		return false;
	}
	pg_log("rx: shaders loaded OK (world, level, hud, ui_tex)");

	const XsdkDepthStencil d_on = { .depth_test = true, .depth_write = true, .depth_compare = XSDK_COMPARE_LESS_EQUAL };
	const XsdkDepthStencil d_off = { .depth_test = false, .depth_write = false, .depth_compare = XSDK_COMPARE_ALWAYS };
	xsdk_gpu_depth_stencil_state(&s_r.depth_on, &d_on);
	xsdk_gpu_depth_stencil_state(&s_r.depth_off, &d_off);
	const XsdkBlend b_off = {
		.color_source = XSDK_BLEND_ONE, .color_dest = XSDK_BLEND_ZERO, .color_op = XSDK_BLEND_OP_ADD,
		.alpha_source = XSDK_BLEND_ONE, .alpha_dest = XSDK_BLEND_ZERO, .alpha_op = XSDK_BLEND_OP_ADD,
		.write_mask = XSDK_WRITE_ALL,
	};
	const XsdkBlend b_alpha = {
		.color_source = XSDK_BLEND_SRC_ALPHA, .color_dest = XSDK_BLEND_ONE_MINUS_SRC_ALPHA, .color_op = XSDK_BLEND_OP_ADD,
		.alpha_source = XSDK_BLEND_ONE, .alpha_dest = XSDK_BLEND_ONE_MINUS_SRC_ALPHA, .alpha_op = XSDK_BLEND_OP_ADD,
		.write_mask = XSDK_WRITE_ALL,
	};
	xsdk_gpu_blend_state(&s_r.blend_off, &b_off);
	xsdk_gpu_blend_state(&s_r.blend_alpha, &b_alpha);
	const XsdkRaster r_none = { .cull = XSDK_CULL_NONE, .front_clockwise = false, .fill = XSDK_FILL_SOLID };
	xsdk_gpu_raster_state(&s_r.cull_none, &r_none);
	const XsdkSampler sw = { .mag_filter = XSDK_FILTER_POINT, .min_filter = XSDK_FILTER_LINEAR, .mip_filter = XSDK_FILTER_POINT, .address_u = XSDK_ADDRESS_WRAP, .address_v = XSDK_ADDRESS_WRAP };
	const XsdkSampler sc = { .mag_filter = XSDK_FILTER_LINEAR, .min_filter = XSDK_FILTER_LINEAR, .mip_filter = XSDK_FILTER_POINT, .address_u = XSDK_ADDRESS_CLAMP, .address_v = XSDK_ADDRESS_CLAMP };
	xsdk_texture_sampler_state(&s_r.samp_wrap, &sw);
	xsdk_texture_sampler_state(&s_r.samp_clamp, &sc);

	if (!upload_core_assets(assets)) { pg_log("rx: FATAL upload_core_assets failed"); return false; }

	for (int i = 0; i < PG3D_SWAP_BUFFERS; i++) {
		FrameSlot *sl = &s_r.slots[i];
		uint32_t off = 0;
		sl->dyn_v_off = off;   off += align_up(PG3D_DYN_MAX_VERTS * (uint32_t)sizeof(Pg3dVertex), 64u);
		sl->dyn_i_off = off;   off += align_up(PG3D_DYN_MAX_INDICES * (uint32_t)sizeof(uint16_t), 64u);
		sl->hcol_v_off = off;  off += align_up(PG3D_HUD_COL_MAX_QUADS * 4u * (uint32_t)sizeof(HudColVert), 64u);
		sl->hcol_i_off = off;  off += align_up(PG3D_HUD_COL_MAX_QUADS * 6u * (uint32_t)sizeof(uint16_t), 64u);
		sl->uitex_v_off = off; off += align_up(PG3D_UI_TEX_MAX_QUADS * 4u * (uint32_t)sizeof(Pg3dVertex), 64u);
		sl->uitex_i_off = off; off += align_up(PG3D_UI_TEX_MAX_QUADS * 6u * (uint32_t)sizeof(uint16_t), 64u);
		sl->font_v_off = off;  off += align_up(PG3D_FONT_MAX_QUADS * 4u * (uint32_t)sizeof(HudColVert), 64u);
		sl->font_i_off = off;  off += align_up(PG3D_FONT_MAX_QUADS * 6u * (uint32_t)sizeof(uint16_t), 64u);
		sl->mem = xsdk_gpu_alloc(off);
		if (!sl->mem) { pg_log("rx: FATAL slot %d alloc (%u B) failed", i, (unsigned)off); return false; }
	}
	if (NT_SUCCESS(xsdk_text_open())) s_r.text_open = true;
	else pg_log("rx: WARN xsdk_text_open failed");
	st = xsdk_present_open(XSDK_DISPLAY_720P, PG3D_SWAP_BUFFERS, PG3D_SWAP_INTERVAL, &s_r.width, &s_r.height);
	if (!NT_SUCCESS(st)) { pg_log("rx: FATAL xsdk_present_open failed: 0x%08X", (unsigned)st); return false; }
	s_r.present_open = true;
	pg_log("rx: Xenos display ready %ux%u", (unsigned)s_r.width, (unsigned)s_r.height);
	return true;
}

void pg3d_render_shutdown(void)
{
	free_level_gpu();
	if (s_r.present_open) { xsdk_present_close(); s_r.present_open = false; }
	if (s_r.text_open) { xsdk_text_close(); s_r.text_open = false; }
	for (int i = 0; i < PG3D_SWAP_BUFFERS; i++)
		if (s_r.slots[i].mem) { xsdk_gpu_free(s_r.slots[i].mem); s_r.slots[i].mem = NULL; }
	if (s_r.core_geo_mem) { xsdk_gpu_free(s_r.core_geo_mem); s_r.core_geo_mem = NULL; }
	if (s_r.core_tex_mem) { xsdk_gpu_free(s_r.core_tex_mem); s_r.core_tex_mem = NULL; }
	if (s_r.open) { xsdk_gpu_close(); s_r.open = false; }
}

void pg3d_render_size(uint32_t *w, uint32_t *h) { if (w) *w = s_r.width ? s_r.width : 1280; if (h) *h = s_r.height ? s_r.height : 720; }
bool pg3d_render_should_quit(void) { return false; }

typedef struct { uint32_t vc, ic; } DynBuf;
static void dyn_box(DynBuf *d, PgVec3 center, PgVec3 half, float r, float g, float b, float a)
{
	if (d->vc + 24 > PG3D_DYN_MAX_VERTS || d->ic + 36 > PG3D_DYN_MAX_INDICES) return;
	const float x0 = center.x - half.x, x1 = center.x + half.x;
	const float y0 = center.y - half.y, y1 = center.y + half.y;
	const float z0 = center.z - half.z, z1 = center.z + half.z;
	static const int faces[6][4] = { {0,1,2,3},{5,4,7,6},{4,0,3,7},{1,5,6,2},{3,2,6,7},{4,5,1,0} };
	static const float shade[6] = { 0.90f, 0.85f, 0.80f, 0.88f, 1.0f, 0.65f };
	const float cr[8][3] = { {x0,y0,z0},{x1,y0,z0},{x1,y1,z0},{x0,y1,z0},{x0,y0,z1},{x1,y0,z1},{x1,y1,z1},{x0,y1,z1} };
	for (int f = 0; f < 6; f++) {
		const uint16_t base = (uint16_t)d->vc;
		for (int c = 0; c < 4; c++) {
			const float *p = cr[faces[f][c]];
			s_dyn_v[d->vc++] = (Pg3dVertex){ p[0], p[1], p[2], r*shade[f], g*shade[f], b*shade[f], a, 0.5f, 0.5f };
		}
		s_dyn_i[d->ic++] = base + 0; s_dyn_i[d->ic++] = base + 1; s_dyn_i[d->ic++] = base + 2;
		s_dyn_i[d->ic++] = base + 0; s_dyn_i[d->ic++] = base + 2; s_dyn_i[d->ic++] = base + 3;
	}
}

static void dyn_quad_strip(DynBuf *d, PgVec3 a, PgVec3 b, float w, float r, float g, float bl, float al)
{
	if (d->vc + 4 > PG3D_DYN_MAX_VERTS || d->ic + 6 > PG3D_DYN_MAX_INDICES) return;
	const uint16_t base = (uint16_t)d->vc;
	s_dyn_v[d->vc++] = (Pg3dVertex){ a.x, a.y - w, a.z, r, g, bl, al, 0, 0 };
	s_dyn_v[d->vc++] = (Pg3dVertex){ a.x, a.y + w, a.z, r, g, bl, al, 0, 1 };
	s_dyn_v[d->vc++] = (Pg3dVertex){ b.x, b.y + w, b.z, r, g, bl, al, 1, 1 };
	s_dyn_v[d->vc++] = (Pg3dVertex){ b.x, b.y - w, b.z, r, g, bl, al, 1, 0 };
	s_dyn_i[d->ic++] = base + 0; s_dyn_i[d->ic++] = base + 1; s_dyn_i[d->ic++] = base + 2;
	s_dyn_i[d->ic++] = base + 0; s_dyn_i[d->ic++] = base + 2; s_dyn_i[d->ic++] = base + 3;
}

static void set_world_shader(const float fog_color[4])
{
	xsdk_gpu_set_shaders(&s_r.world_vs, &s_r.world_ps);
	xsdk_built_shader_set_literals(&world_vert);
	xsdk_built_shader_set_literals(&world_frag);
	xsdk_gpu_set_pixel_constants(WORLD_FRAG_PUSH, fog_color, WORLD_FRAG_PUSH_REGISTERS);
}

static void draw_world_mvp(const PgMat4 *mvp, const float fog_params[4])
{
	float push[20];
	memcpy(&push[0], mvp->m, 64);
	memcpy(&push[16], fog_params, 16);
	xsdk_gpu_set_vertex_constants(WORLD_VERT_PUSH, push, WORLD_VERT_PUSH_REGISTERS);
}

static void draw_geo_batches(volatile uint32_t *base_mem, const GpuBatch *batches, uint32_t count,
	const XsdkTexture *tex_arr, uint32_t tex_count, const XsdkTexture *override_tex)
{
	const uint32_t gpu_base = xsdk_gpu_address(base_mem);
	for (uint32_t i = 0; i < count; i++) {
		const GpuBatch *bt = &batches[i];
		if (!bt->i_count || !bt->v_bytes) continue;
		const XsdkTexture *tx = override_tex ? override_tex
			: (bt->tex_idx < tex_count ? &tex_arr[bt->tex_idx] : &s_r.white_tex);
		if (tx != s_last_tex0) {
			xsdk_gpu_set_texture(0, tx, &s_r.samp_wrap);
			s_last_tex0 = tx;
		}
		xsdk_gpu_set_vertices(0, gpu_base + bt->v_off, bt->v_bytes);
		xsdk_gpu_draw_indexed(XSDK_PRIMITIVE_TRIANGLE_LIST, gpu_base + bt->i_off, bt->i_count, false);
	}
}

static void draw_rig_cached(const GpuRig *grig, const PgMat4 pw[PG3D_MAX_PARTS],
	const PgMat4 *vp_mat, const XsdkTexture *override_tex,
	const float fog_params[4], const float fog_color[4], bool red_flash)
{
	const float flash_p[4] = { -1000.0f, 1.0f, 1.0f, 0.0f };
	const float flash_c[4] = { 1.0f, 0.22f, 0.18f, 1.0f };
	if (red_flash) xsdk_gpu_set_pixel_constants(WORLD_FRAG_PUSH, flash_c, WORLD_FRAG_PUSH_REGISTERS);
	for (uint32_t i = 0; i < grig->part_count; i++) {
		if (grig->parts[i].batch_count == 0) continue;
		const PgMat4 pmvp = pg_mat4_mul(vp_mat, &pw[i]);
		draw_world_mvp(&pmvp, red_flash ? flash_p : fog_params);
		draw_geo_batches(s_r.core_geo_mem, grig->parts[i].batches, grig->parts[i].batch_count,
			grig->tex, grig->tex_count, override_tex);
	}
	if (red_flash) xsdk_gpu_set_pixel_constants(WORLD_FRAG_PUSH, fog_color, WORLD_FRAG_PUSH_REGISTERS);
}

static void hud_reset(void) { s_hcol_count = 0; s_ui_count = 0; s_txt_count = 0; }
static void hud_rect(float x, float y, float w, float h, uint32_t argb) { if (s_hcol_count < PG3D_HUD_COL_MAX_QUADS) s_hcol_q[s_hcol_count++] = (HudColQuad){ x, y, w, h, argb }; }
static void hud_ui(const Pg3dAssets *a, const char *key, float x, float y, float w, float h, uint32_t argb, PgViewport clip) {
	const int32_t idx = pg3d_ui_find(a, key);
	if (idx >= 0 && s_ui_count < PG3D_UI_TEX_MAX_QUADS) s_ui_q[s_ui_count++] = (UiTexQuad){ idx, x, y, w, h, 0, 0, 1, 1, argb, clip };
}
static void hud_text(PgViewport clip, int32_t x, int32_t y, uint32_t scale, uint32_t argb, const char *fmt, ...) {
	if (s_txt_count >= PG3D_MAX_TEXT_ITEMS) return;
	HudTextItem *t = &s_txt[s_txt_count++];
	t->x = x; t->y = y; t->scale = scale; t->argb = argb; t->clip = clip;
	va_list ap; va_start(ap, fmt); vsnprintf(t->text, sizeof(t->text), fmt, ap); va_end(ap);
}

static void build_hud(const Pg3dGame *g, const PgPadState pads[4], uint32_t fps)
{
	hud_reset();
	const Pg3dAssets *a = g->assets;
	const Pg3dStrings *tr = pg3d_loc_get(g->lang);
	const uint32_t W = s_r.width, H = s_r.height;
	const PgViewport full = { 0, 0, W, H };

	if (g->scene == PG3D_SCENE_MENU) {
		hud_rect(0, 0, (float)W, (float)H, 0x90000000u);
		hud_ui(a, "splash", W * 0.5f - 280.0f, 32.0f, 560.0f, 210.0f, 0xFFFFFFFFu, full);
		hud_ui(a, "best_score", W * 0.5f - 140.0f, 256.0f, 280.0f, 56.0f, 0xFFFFFFFFu, full);
		hud_text(full, (int32_t)W / 2 - 42, 274, 2, 0xFFFFD840u, "%d", g->best_score);
		char lang_item[64];
		snprintf(lang_item, sizeof(lang_item), tr->menu_lang_fmt, tr->lang_name);
		const char *items[5] = { tr->menu_play, tr->menu_local, pg3d_audio_is_enabled() ? tr->audio_on : tr->audio_off, lang_item, tr->menu_quit };
		for (int i = 0; i < 5; i++) {
			const bool sel = (g->menu_cursor == i);
			hud_rect(W * 0.5f - 200.0f, 332.0f + i * 56.0f, 400.0f, 46.0f, sel ? 0xDD1E3A5Fu : 0xAA111827u);
			if (sel) hud_rect(W * 0.5f - 200.0f, 332.0f + i * 56.0f, 8.0f, 46.0f, 0xFF38BDF8u);
			hud_text(full, (int32_t)W / 2 - 170, 347 + i * 56, 2, sel ? 0xFFFFFFFFu : 0xFFCBD5E1u, "%s", items[i]);
		}
		hud_ui(a, "start_btn", W * 0.5f + 224.0f, 332.0f, 180.0f, 80.0f, 0xFFFFFFFFu, full);
		hud_text(full, 40, (int32_t)H - 38, 1, 0xFFE2E8F0u,
			tr->menu_footer_fmt, a->level_count, (unsigned)a->weapon_count, (unsigned)fps);
		return;
	}
	if (g->scene == PG3D_SCENE_LOBBY) {
		hud_rect(0, 0, (float)W, (float)H, 0xB8080D16u);
		hud_text(full, 80, 44, 3, 0xFF38BDF8u, "%s", tr->lobby_title);
		const Pg3dLevelInfo *li = &a->levels[g->current_level];
		const char *labels[8] = {
			tr->lbl_players, tr->lbl_map, tr->lbl_mode, tr->lbl_bots,
			tr->lbl_weapons, tr->lbl_sens, tr->lbl_lang, tr->lbl_start
		};
		char vals[8][64];
		snprintf(vals[0], 64, tr->val_split_fmt, g->local_players);
		snprintf(vals[1], 64, "<  %s (%d/%d)  >", pg3d_loc_map_name(g->lang, li->name), g->current_level + 1, a->level_count);
		snprintf(vals[2], 64, "<  %s  >", g->mode == PG3D_MODE_CTF ? tr->mode_ctf : (g->mode == PG3D_MODE_DM ? tr->mode_dm : tr->mode_coop));
		if (g->bot_count > 0) {
			char btxt[32];
			snprintf(btxt, sizeof(btxt), tr->bots_fmt, g->bot_count);
			snprintf(vals[3], 64, "<  %s  >", btxt);
		} else {
			snprintf(vals[3], 64, "<  %s  >", tr->bots_off);
		}
		snprintf(vals[4], 64, "<  %s  >", g->unlock_all_weapons ? tr->wpn_all : tr->wpn_classic);
		snprintf(vals[5], 64, "<  %.2fx  >", g->sensitivity);
		snprintf(vals[6], 64, "<  %s  >", tr->lang_name);
		snprintf(vals[7], 64, "%s", tr->press_start);
		for (int i = 0; i < 8; i++) {
			const bool sel = (g->lobby_cursor == i);
			hud_rect(72.0f, 112.0f + i * 54.0f, 708.0f, 44.0f, sel ? 0xDD1E3A5Fu : 0xAA0F172Au);
			hud_text(full, 92, 126 + i * 54, 2, sel ? 0xFFFFFFFFu : 0xFFCBD5E1u, "%s", labels[i]);
			hud_text(full, 360, 126 + i * 54, 2, sel ? 0xFFFFD840u : 0xFF94A3B8u, "%s", vals[i]);
		}
		for (int p = 0; p < 4; p++) {
			hud_rect(820.0f, 120.0f + p * 98.0f, 392.0f, 84.0f, p < g->local_players ? 0xCC1E293Bu : 0x660F172Au);
			hud_rect(820.0f, 120.0f + p * 98.0f, 10.0f, 84.0f, g->players[p].color_argb);
			hud_text(full, 844, 134 + p * 98, 2, p < g->local_players ? 0xFFFFFFFFu : 0xFF64748Bu, tr->player_pad_fmt, p + 1, p + 1);
			hud_text(full, 844, 168 + p * 98, 1, pads[p].connected ? 0xFF4ADE80u : 0xFFFBBF24u,
				p < g->local_players ? (pads[p].connected ? tr->pad_ready : tr->pad_plug) : tr->pad_inactive);
		}
		return;
	}
	if (g->scene == PG3D_SCENE_LOADING) {
		char key[24];
		if (g->all_levels_completed > 0 && g->current_level == 0) snprintf(key, sizeof(key), "next_loop");
		else snprintf(key, sizeof(key), "load_%d", (g->current_level < 7 ? g->current_level + 1 : 1));
		hud_ui(a, key, 0, 0, (float)W, (float)H, 0xFFFFFFFFu, full);
		hud_rect(0, (float)H - 64.0f, (float)W, 64.0f, 0xB0000000u);
		hud_text(full, 40, (int32_t)H - 46, 2, 0xFFFFFFFFu, tr->loading_fmt,
			pg3d_loc_map_name(g->lang, a->levels[g->current_level].name), g->local_players, g->pvp_mode ? "PVP" : "CO-OP");
		return;
	}

	const int32_t lc = g->local_players;
	for (int32_t p = 0; p < lc; p++) {
		const Pg3dPlayer *pl = &g->players[p];
		const PgViewport vp = pg_mp_viewport(p, lc, W, H);
		const float sc = (lc <= 1) ? 1.0f : (lc == 2 ? 0.80f : 0.65f);
		const int32_t tscale = (lc <= 2) ? 2 : 1;
		if (pl->hurt_flash > 0.01f) {
			const uint32_t al = (uint32_t)(pg_clampf(pl->hurt_flash * 1.4f, 0.0f, 0.85f) * 255.0f);
			hud_ui(a, "blood", (float)vp.x, (float)vp.y, (float)vp.w, (float)vp.h, (al << 24) | 0x00FFFFFFu, vp);
		}
		const float cs = 36.0f * sc;
		hud_ui(a, "aim", vp.x + vp.w * 0.5f - cs * 0.5f, vp.y + vp.h * 0.5f - cs * 0.5f, cs, cs, 0xE0FFFFFFu, vp);
		const float hs = 28.0f * sc;
		for (int h = 0; h < pl->health; h++)
			hud_ui(a, "heart", vp.x + 12.0f + h * (hs + 3.0f), vp.y + 10.0f, hs, hs, 0xFFFFFFFFu, vp);
		const int32_t left = pg3d_enemies_to_kill(g) - g->dead_zombies;
		hud_ui(a, "score_base", vp.x + vp.w - 190.0f * sc, vp.y + 8.0f, 180.0f * sc, 54.0f * sc, 0xE0FFFFFFu, vp);
		if (g->mode == PG3D_MODE_CTF) {
			const int sec = (int)(g->match_timer > 0.0f ? g->match_timer : 0.0f);
			hud_text(vp, (int32_t)(vp.x + vp.w - 180 * sc), (int32_t)(vp.y + 32 * sc), tscale, 0xFF38BDF8u,
				tr->hud_ctf_fmt, g->team_score[0], g->team_score[1], sec / 60, sec % 60);
		} else if (g->mode == PG3D_MODE_DM) {
			const int sec = (int)(g->match_timer > 0.0f ? g->match_timer : 0.0f);
			hud_text(vp, (int32_t)(vp.x + vp.w - 178 * sc), (int32_t)(vp.y + 32 * sc), tscale, 0xFFFFD840u,
				tr->hud_dm_fmt, pl->kills, sec / 60, sec % 60);
		} else {
			if (g->portal_active)
				hud_text(vp, (int32_t)(vp.x + vp.w - 180 * sc), (int32_t)(vp.y + 32 * sc), tscale, 0xFF38BDF8u, "%s", tr->portal_open);
			else
				hud_text(vp, (int32_t)(vp.x + vp.w - 174 * sc), (int32_t)(vp.y + 32 * sc), tscale, 0xFFFFFFFFu,
					tr->hud_coop_fmt, left > 0 ? left : 0, g->score);
		}
		if (g->event_timer > 0.0f && p == 0) {
			const char *bmsg = pg3d_loc_banner(g->lang, g->event_banner);
			hud_rect(W * 0.5f - 230.0f, 66.0f, 460.0f, 36.0f, 0xB00F172Au);
			hud_text(full, (int32_t)W / 2 - pg3d_utf8_strlen(bmsg) * 6, 75, 2, 0xFFFFD840u, "%s", bmsg);
		}
		const Pg3dWeaponDef *wd = &a->weapons[pl->cur_weapon];
		char wkey[24];
		snprintf(wkey, sizeof(wkey), "wpn_%d", pl->cur_weapon + 1);
		hud_ui(a, wkey, vp.x + vp.w - 148.0f * sc, vp.y + vp.h - 72.0f * sc, 132.0f * sc, 60.0f * sc, 0xFFFFFFFFu, vp);
		if (!wd->is_melee) {
			hud_ui(a, "ammo_icon", vp.x + 12.0f, vp.y + vp.h - 48.0f * sc, 36.0f * sc, 36.0f * sc, 0xFFFFFFFFu, vp);
			hud_text(vp, vp.x + (int32_t)(54 * sc), vp.y + (int32_t)(vp.h - 40 * sc), tscale, 0xFFFFF59Du,
				"%d / %d", pl->clip[pl->cur_weapon], pl->backpack[pl->cur_weapon]);
		} else {
			hud_text(vp, vp.x + 14, vp.y + (int32_t)(vp.h - 38 * sc), tscale, 0xFFE2E8F0u, "%s", pg3d_loc_weapon_name(g->lang, wd->name));
		}
		if (pl->reload_timer > 0.0f)
			hud_text(vp, vp.x + (int32_t)(vp.w * 0.5f - pg3d_utf8_strlen(tr->reloading) * 3 * tscale),
				vp.y + (int32_t)(vp.h * 0.62f), tscale, 0xFFFFD840u, "%s", tr->reloading);
	}
	if (lc == 2) hud_rect(0, H * 0.5f - 2.0f, (float)W, 4.0f, 0xFF000000u);
	else if (lc == 3) {
		hud_rect(0, H * 0.5f - 2.0f, (float)W, 4.0f, 0xFF000000u);
		hud_rect(W * 0.5f - 2.0f, H * 0.5f, 4.0f, H * 0.5f, 0xFF000000u);
	} else if (lc == 4) {
		hud_rect(0, H * 0.5f - 2.0f, (float)W, 4.0f, 0xFF000000u);
		hud_rect(W * 0.5f - 2.0f, 0, 4.0f, (float)H, 0xFF000000u);
	}
	if (g->scene == PG3D_SCENE_PAUSED) {
		hud_ui(a, "pause_bg", 0, 0, (float)W, (float)H, 0xC0FFFFFFu, full);
		hud_ui(a, "pause_title", W * 0.5f - 180.0f, 100.0f, 360.0f, 80.0f, 0xFFFFFFFFu, full);
		char lang_item[64];
		snprintf(lang_item, sizeof(lang_item), tr->menu_lang_fmt, tr->lang_name);
		const char *pi[5] = { tr->pause_resume, pg3d_audio_is_enabled() ? tr->audio_on : tr->audio_off, lang_item, tr->pause_restart, tr->pause_menu };
		for (int i = 0; i < 5; i++) {
			hud_rect(W * 0.5f - 200.0f, 210.0f + i * 58.0f, 400.0f, 48.0f, g->pause_cursor == i ? 0xDD1E3A5Fu : 0xAA0F172Au);
			hud_text(full, (int32_t)W / 2 - 170, 226 + i * 58, 2, 0xFFFFFFFFu, "%s", pi[i]);
		}
	} else if (g->scene == PG3D_SCENE_GAMEOVER) {
		hud_ui(a, "gameover", 0, 0, (float)W, (float)H, 0xF0FFFFFFu, full);
		hud_text(full, (int32_t)W / 2 - 130, 500, 3, 0xFFFFD840u, tr->gameover_score_fmt, g->score);
	} else if (g->scene == PG3D_SCENE_RESULTS) {
		hud_rect(0, 0, (float)W, (float)H, 0xD0080D16u);
		const char *win = g->mode == PG3D_MODE_CTF
			? (g->winner_team == 0 ? tr->win_blue : (g->winner_team == 1 ? tr->win_red : tr->win_draw))
			: tr->match_complete;
		hud_text(full, (int32_t)W / 2 - pg3d_utf8_strlen(win) * 9, 140, 3, g->winner_team == 0 ? 0xFF38BDF8u : 0xFFFB7185u, "%s", win);
		if (g->mode == PG3D_MODE_CTF)
			hud_text(full, (int32_t)W / 2 - 180, 220, 3, 0xFFFFFFFFu, tr->results_ctf_fmt, g->team_score[0], g->team_score[1]);
		for (int p = 0; p < g->local_players; p++)
			hud_text(full, (int32_t)W / 2 - 190, 300 + p * 36, 2, g->players[p].color_argb,
				tr->results_player_fmt, p + 1, g->players[p].kills, g->players[p].deaths);
		hud_text(full, (int32_t)W / 2 - pg3d_utf8_strlen(tr->results_hint) * 6, 540, 2, 0xFFFFD840u, "%s", tr->results_hint);
	}
}

static void render_viewport_world(const Pg3dGame *g, const Pg3dLevel *lv, const PgMat4 *vp_mat,
	const PgMat4 *proj_mat, PgViewport vp, int32_t skip_player, const Pg3dPlayer *vm_player,
	uint32_t dyn_v_bytes, uint32_t dyn_i_count, const FrameSlot *sl, const float fog_params[4], const float fog_color[4])
{
	xsdk_gpu_set_viewport((float)vp.x, (float)vp.y, (float)vp.w, (float)vp.h, 0.0f, 1.0f);
	xsdk_gpu_set_scissor(vp.x, vp.y, vp.w, vp.h);
	xsdk_gpu_set_depth_stencil(&s_r.depth_on);
	xsdk_gpu_set_blend(&s_r.blend_off);
	xsdk_gpu_set_raster(&s_r.cull_none);

	// 1. Original Level Geometry with REAL baked EXR lightmaps (level.vert/frag, 44-byte vertex)
	if (s_r.lvl_geo_mem && s_r.lvl_batch_count > 0) {
		xsdk_gpu_set_shaders(&s_r.level_vs, &s_r.level_ps);
		xsdk_built_shader_set_literals(&level_vert);
		xsdk_built_shader_set_literals(&level_frag);
		float lp_v[20]; memcpy(&lp_v[0], vp_mat->m, 64); memcpy(&lp_v[16], fog_params, 16);
		xsdk_gpu_set_vertex_constants(LEVEL_VERT_PUSH, lp_v, LEVEL_VERT_PUSH_REGISTERS);
		const uint32_t gbase = xsdk_gpu_address(s_r.lvl_geo_mem);
		for (uint32_t i = 0; i < s_r.lvl_batch_count; i++) {
			const GpuBatch *bt = &s_r.lvl_batches[i];
			if (!bt->i_count || !bt->v_bytes) continue;
			const bool has_lm = (bt->lm_idx >= 0 && (uint32_t)bt->lm_idx < s_r.lvl_lm_count);
			const float fc_lm[4] = { fog_color[0], fog_color[1], fog_color[2], has_lm ? 1.0f : 0.0f };
			xsdk_gpu_set_pixel_constants(LEVEL_FRAG_PUSH, fc_lm, LEVEL_FRAG_PUSH_REGISTERS);
			xsdk_gpu_set_texture(0, bt->tex_idx < s_r.lvl_tex_count ? &s_r.lvl_tex[bt->tex_idx] : &s_r.white_tex, &s_r.samp_wrap);
			xsdk_gpu_set_texture(1, has_lm ? &s_r.lvl_lm[bt->lm_idx] : &s_r.white_tex, &s_r.samp_clamp);
			xsdk_gpu_set_vertices(0, gbase + bt->v_off, bt->v_bytes);
			xsdk_gpu_draw_indexed(XSDK_PRIMITIVE_TRIANGLE_LIST, gbase + bt->i_off, bt->i_count, false);
		}
	}

	// Switch to 36-byte world shader for animated rigs, weapons, and dynamic geometry
	set_world_shader(fog_color);
	s_last_tex0 = NULL;

	// Camera forward & eye for fast behind-camera & fog culling (huge campaign FPS win!)
	PgVec3 cam_eye = pg_v3(0, 0, 0), cam_fwd = pg_v3(0, 0, 1);
	if (vm_player) {
		cam_eye = pg_v3(vm_player->pos.x, vm_player->pos.y + 1.56f, vm_player->pos.z);
		cam_fwd = pg3d_lh_forward(vm_player->yaw, vm_player->pitch);
	}
	const float cull_dist2 = (lv->fog_enabled && lv->fog_end > 8.0f)
		? (lv->fog_end + 8.0f) * (lv->fog_end + 8.0f) : 110.0f * 110.0f;

	// 2. XZ-centered, articulated enemies using cached poses + distance/behind culling!
	for (int i = 0; i < PG3D_MAX_ENEMIES_LIVE; i++) {
		if (!s_enm_pose_valid[i]) continue;
		const Pg3dEnemy *e = &g->enemies[i];
		if (vm_player) {
			const float dx = e->pos.x - cam_eye.x, dz = e->pos.z - cam_eye.z;
			if (dx * dx + dz * dz > cull_dist2) continue;
			if (dx * cam_fwd.x + dz * cam_fwd.z < -2.4f) continue;
		}
		const XsdkTexture *skin = (e->skin_idx >= 0 && (uint32_t)e->skin_idx < g->assets->skin_count)
			? &s_r.skin_tex[e->skin_idx] : NULL;
		draw_rig_cached(&s_r.enm_rig[e->type_idx], s_enm_pose[i], vp_mat,
			skin, fog_params, fog_color, e->hit_flash > 0.0f);
	}

	// 3. REAL articulated PG3D-2.7 Player character model for other split-screen players + player-like bots!
	if (g->local_players > 1 && g->scene == PG3D_SCENE_PLAYING) {
		for (int p = 0; p < g->local_players; p++) {
			if (p == skip_player) continue;
			const Pg3dPlayer *pl = &g->players[p];
			if (!pl->alive) continue;
			const PgMat4 tr = pg_mat4_translate(pl->pos.x, pl->pos.y, pl->pos.z);
			const PgMat4 rt = pg_mat4_rotate_y(pl->yaw);
			const PgMat4 ew = pg_mat4_mul(&tr, &rt);
			PgMat4 pw[PG3D_MAX_PARTS], hand_w;
			const bool p_moving = (pl->vel.x * pl->vel.x + pl->vel.z * pl->vel.z) > 0.1f;
			pg3d_eval_human_rig(&g->assets->player_rig, pl->walk_phase, p_moving, 0.0f, &ew, pw, &hand_w);
			draw_rig_cached(&s_r.player_rig, pw, vp_mat, NULL, fog_params, fog_color, pl->hurt_flash > 0.15f);
			if (pl->cur_weapon >= 0 && (uint32_t)pl->cur_weapon < g->assets->weapon_count) {
				const int32_t pwi = pl->cur_weapon;
				const MeshBounds *pmb = &s_r.wpn_bounds[pwi];
				const float pmd = fmaxf(pmb->size.x, fmaxf(pmb->size.y, pmb->size.z));
				const bool is_short = (pwi == 0 || pwi == 2 || pwi == 8 || pwi == 12);
				const float psc = pmd > 0.01f ? (pwi == 9 ? 0.50f : (is_short ? 0.56f : 0.94f)) / pmd : 1.0f;
				PgMat4 wm = pg_mat4_translate(-pmb->center.x, -pmb->center.y, -pmb->center.z);
				const PgMat4 sm = pg_mat4_scale(psc, psc, psc);
				wm = pg_mat4_mul(&sm, &wm);
				if (pwi == 9) {
					const PgMat4 kr = pg_mat4_rotate_x(1.70f);
					wm = pg_mat4_mul(&kr, &wm);
				}
				const PgMat4 grip = pg_mat4_translate(0.0f, pwi == 9 ? 0.14f : 0.08f, pwi == 9 ? 0.04f : (is_short ? 0.10f : 0.18f));
				wm = pg_mat4_mul(&grip, &wm);
				wm = pg_mat4_mul(&hand_w, &wm);
				const PgMat4 wmvp = pg_mat4_mul(vp_mat, &wm);
				draw_world_mvp(&wmvp, fog_params);
				draw_geo_batches(s_r.core_geo_mem, s_r.wpn_batches[pwi], s_r.wpn_batch_count[pwi], s_r.wpn_tex[pwi], s_r.wpn_tex_count[pwi], NULL);
			}
		}
	}
	if (g->mode != PG3D_MODE_COOP && g->scene == PG3D_SCENE_PLAYING) {
		for (int bi = 0; bi < PG3D_MAX_BOTS; bi++) {
			const Pg3dBot *b = &g->bots[bi];
			if (!b->active || !b->alive) continue;
			if (vm_player) {
				const float dx = b->pos.x - cam_eye.x, dz = b->pos.z - cam_eye.z;
				if (dx * dx + dz * dz > cull_dist2 || dx * cam_fwd.x + dz * cam_fwd.z < -2.4f) continue;
			}
			const PgMat4 tr = pg_mat4_translate(b->pos.x, b->pos.y, b->pos.z);
			const PgMat4 rt = pg_mat4_rotate_y(b->yaw);
			const PgMat4 ew = pg_mat4_mul(&tr, &rt);
			const float sw = b->swing_timer > 0.0f ? sinf((1.0f - b->swing_timer / 0.22f) * PG_PI) : 0.0f;
			PgMat4 pw[PG3D_MAX_PARTS], hand_w;
			pg3d_eval_human_rig(&g->assets->player_rig, b->walk_phase, true, sw, &ew, pw, &hand_w);
			draw_rig_cached(&s_r.player_rig, pw, vp_mat, NULL, fog_params, fog_color, b->hurt_flash > 0.05f);
			if (b->weapon_idx >= 0 && (uint32_t)b->weapon_idx < g->assets->weapon_count) {
				const int32_t bwi = b->weapon_idx;
				const MeshBounds *bmb = &s_r.wpn_bounds[bwi];
				const float bmd = fmaxf(bmb->size.x, fmaxf(bmb->size.y, bmb->size.z));
				const bool is_short = (bwi == 0 || bwi == 2 || bwi == 8 || bwi == 12);
				const float bsc = bmd > 0.01f ? (bwi == 9 ? 0.50f : (is_short ? 0.56f : 0.94f)) / bmd : 1.0f;
				PgMat4 wm = pg_mat4_translate(-bmb->center.x, -bmb->center.y, -bmb->center.z);
				const PgMat4 sm = pg_mat4_scale(bsc, bsc, bsc);
				wm = pg_mat4_mul(&sm, &wm);
				if (bwi == 9) {
					const PgMat4 kr = pg_mat4_rotate_x(1.70f + sw * 0.65f);
					wm = pg_mat4_mul(&kr, &wm);
				}
				const PgMat4 grip = pg_mat4_translate(0.0f, bwi == 9 ? 0.14f : 0.08f, bwi == 9 ? 0.04f : (is_short ? 0.10f : 0.18f));
				wm = pg_mat4_mul(&grip, &wm);
				wm = pg_mat4_mul(&hand_w, &wm);
				const PgMat4 wmvp = pg_mat4_mul(vp_mat, &wm);
				draw_world_mvp(&wmvp, fog_params);
				draw_geo_batches(s_r.core_geo_mem, s_r.wpn_batches[bwi], s_r.wpn_batch_count[bwi], s_r.wpn_tex[bwi], s_r.wpn_tex_count[bwi], NULL);
			}
		}
	}

	// 4. Weapon pickups (all 14 real 3D meshes!)
	for (int i = 0; i < PG3D_MAX_BONUSES; i++) {
		const Pg3dBonus *b = &g->bonuses[i];
		if (!b->active || b->kind != PG3D_BONUS_WEAPON) continue;
		const int32_t wi = b->weapon_idx;
		if (wi < 0 || (uint32_t)wi >= g->assets->weapon_count) continue;
		const MeshBounds *mb = &s_r.wpn_bounds[wi];
		const float max_d = fmaxf(mb->size.x, fmaxf(mb->size.y, mb->size.z));
		const float sc = max_d > 0.01f ? 0.85f / max_d : 1.0f;
		const PgMat4 tr = pg_mat4_translate(b->pos.x, b->pos.y + 0.9f + sinf(b->spin * 2.0f) * 0.14f, b->pos.z);
		const PgMat4 rt = pg_mat4_rotate_y(b->spin);
		const PgMat4 sm = pg_mat4_scale(sc, sc, sc);
		const PgMat4 c0 = pg_mat4_translate(-mb->center.x, -mb->center.y, -mb->center.z);
		PgMat4 m = pg_mat4_mul(&sm, &c0); m = pg_mat4_mul(&rt, &m); m = pg_mat4_mul(&tr, &m);
		const PgMat4 bmvp = pg_mat4_mul(vp_mat, &m);
		draw_world_mvp(&bmvp, fog_params);
		draw_geo_batches(s_r.core_geo_mem, s_r.wpn_batches[wi], s_r.wpn_batch_count[wi], s_r.wpn_tex[wi], s_r.wpn_tex_count[wi], NULL);
	}

	// 5. Dynamic colored boxes (pickups, portal beacon, tracers, player indicator diamonds)
	if (dyn_i_count > 0) {
		draw_world_mvp(vp_mat, fog_params);
		xsdk_gpu_set_blend(&s_r.blend_alpha);
		xsdk_gpu_set_texture(0, &s_r.white_tex, &s_r.samp_clamp);
		xsdk_gpu_set_vertices(0, xsdk_gpu_address(sl->mem) + sl->dyn_v_off, dyn_v_bytes);
		xsdk_gpu_draw_indexed(XSDK_PRIMITIVE_TRIANGLE_LIST, xsdk_gpu_address(sl->mem) + sl->dyn_i_off, dyn_i_count, false);
		xsdk_gpu_set_blend(&s_r.blend_off);
	}
	(void)lv;

	// 6. First-person weapon viewmodel driven by REAL .anim Shoot/Reload curves!
	if (vm_player && vm_player->alive) {
		const int32_t wi = vm_player->cur_weapon;
		const Pg3dWeaponDef *wd = &g->assets->weapons[wi];
		const MeshBounds *mb = &s_r.wpn_bounds[wi];
		const float max_d = fmaxf(mb->size.x, fmaxf(mb->size.y, mb->size.z));
		const bool is_knife = (wi == 9);
		const float sc = max_d > 0.01f ? (is_knife ? 0.44f : 0.56f) / max_d : 1.0f;
		float anim_kick_z = 0.0f, anim_dip_y = 0.0f;
		if (vm_player->gun_flash_timer > 0.0f && wd->shoot_key_count > 0) {
			float pos[3] = { 0 };
			pg3d_sample_pos_keys(wd->shoot_keys, wd->shoot_key_count, wd->shoot_len * 0.5f, pos);
			anim_kick_z = -0.055f + fabsf(pos[2]) * 0.02f;
		} else if (vm_player->gun_flash_timer > 0.0f) anim_kick_z = -0.055f;
		if (vm_player->reload_timer > 0.0f) {
			const float u = 1.0f - (vm_player->reload_timer / fmaxf(0.1f, wd->reload_len));
			anim_dip_y = -0.14f * sinf(u * PG_PI);
		}
		const float bob_x = sinf(vm_player->walk_phase * 0.5f) * 0.012f;
		const float bob_y = fabsf(cosf(vm_player->walk_phase * 0.5f)) * 0.014f;
		const PgMat4 sm = pg_mat4_scale(sc, sc, sc);
		const PgMat4 c0 = pg_mat4_translate(-mb->center.x, -mb->center.y, -mb->center.z);
		PgMat4 m = pg_mat4_mul(&sm, &c0);
		if (is_knife) {
			// knife.obj blade tip points along -Z after converter rotation; rotate +1.80 rad X to stand upright & slightly forward.
			float sw = 0.0f;
			if (vm_player->shoot_timer > 0.0f) {
				const float u = 1.0f - pg_clampf(vm_player->shoot_timer / fmaxf(0.12f, wd->shoot_len), 0.0f, 1.0f);
				sw = sinf(u * PG_PI);
			}
			const PgMat4 rx = pg_mat4_rotate_x(1.80f + sw * 0.72f);
			const PgMat4 ry = pg_mat4_rotate_y(-0.35f + sw * 0.45f);
			const PgMat4 rz = pg_mat4_rotate_z(0.18f + sw * 0.65f);
			const PgMat4 tr = pg_mat4_translate(0.26f + bob_x - sw * 0.14f, -0.22f - bob_y - sw * 0.06f, 0.46f + sw * 0.10f);
			m = pg_mat4_mul(&rx, &m);
			m = pg_mat4_mul(&ry, &m);
			m = pg_mat4_mul(&rz, &m);
			m = pg_mat4_mul(&tr, &m);
		} else {
			const PgMat4 tr = pg_mat4_translate(0.24f + bob_x, -0.24f - bob_y + anim_dip_y, 0.54f + anim_kick_z);
			const PgMat4 rx = pg_mat4_rotate_x(anim_kick_z * 2.4f + anim_dip_y * 2.0f);
			m = pg_mat4_mul(&rx, &m);
			m = pg_mat4_mul(&tr, &m);
		}
		const PgMat4 vm_mvp = pg_mat4_mul(proj_mat, &m);
		xsdk_gpu_set_viewport((float)vp.x, (float)vp.y, (float)vp.w, (float)vp.h, 0.0f, 0.12f);
		const float no_fog[4] = { 0, 0, 0, 0 };
		draw_world_mvp(&vm_mvp, no_fog);
		draw_geo_batches(s_r.core_geo_mem, s_r.wpn_batches[wi], s_r.wpn_batch_count[wi], s_r.wpn_tex[wi], s_r.wpn_tex_count[wi], NULL);
	}
}

bool pg3d_render_frame(const Pg3dGame *g, const PgPadState pads[PG_MAX_LOCAL_PLAYERS], uint32_t fps)
{
	if (!s_r.present_open) return false;
	const uint32_t slot_idx = s_r.frame_num % PG3D_SWAP_BUFFERS;
	FrameSlot *sl = &s_r.slots[slot_idx];
	if (sl->fence_valid) xsdk_gpu_wait(sl->fence, PG3D_FENCE_TIMEOUT_MS);
	uint32_t address = 0;
	if (!NT_SUCCESS(xsdk_present_begin(&address, PG3D_BEGIN_TIMEOUT_MS))) return false;

	const Pg3dLevel *lv = &g->assets->active_level;
	const float fog_color[4] = { lv->loaded ? lv->fog_color[0] : 0.10f, lv->loaded ? lv->fog_color[1] : 0.13f, lv->loaded ? lv->fog_color[2] : 0.20f, 1.0f };
	const float fog_range = lv->fog_end - lv->fog_start;
	const float fog_params[4] = { lv->fog_start, fog_range > 0.5f ? (1.0f / fog_range) : 0.0f, lv->fog_enabled ? 1.0f : 0.0f, 0.0f };
	const uint32_t clear_argb = pg3d_argb_from_rgb_f(fog_color[0], fog_color[1], fog_color[2]);

	DynBuf db = { 0, 0 };
	for (int i = 0; i < PG3D_MAX_BONUSES; i++) {
		const Pg3dBonus *b = &g->bonuses[i];
		if (!b->active || b->kind == PG3D_BONUS_WEAPON) continue;
		const float bob = sinf(b->spin * 2.5f) * 0.12f;
		if (b->kind == PG3D_BONUS_HEALTH) dyn_box(&db, pg_v3(b->pos.x, b->pos.y + 0.55f + bob, b->pos.z), pg_v3(0.28f,0.28f,0.28f), 1.0f,0.25f,0.30f,1.0f);
		else dyn_box(&db, pg_v3(b->pos.x, b->pos.y + 0.50f + bob, b->pos.z), pg_v3(0.32f,0.22f,0.24f), 0.98f,0.80f,0.22f,1.0f);
	}
	if (g->portal_active && lv->portal_valid)
		dyn_box(&db, pg_v3(lv->portal_pos.x, lv->portal_pos.y + 1.5f, lv->portal_pos.z), pg_v3(1.1f, 1.6f, 0.25f), 0.25f, 0.80f, 1.0f, 0.75f);
	for (int i = 0; i < PG3D_MAX_TRACERS; i++)
		if (g->tracers[i].active) dyn_quad_strip(&db, g->tracers[i].a, g->tracers[i].b, 0.03f, 1.0f, 0.92f, 0.35f, 0.9f);
	if (g->local_players > 1 && g->scene == PG3D_SCENE_PLAYING) {
		for (int p = 0; p < g->local_players; p++) {
			const Pg3dPlayer *pl = &g->players[p];
			if (!pl->alive) continue;
			dyn_box(&db, pg_v3(pl->pos.x, pl->pos.y + 2.25f, pl->pos.z), pg_v3(0.11f,0.11f,0.11f),
				((pl->color_argb>>16)&255)/255.0f, ((pl->color_argb>>8)&255)/255.0f, (pl->color_argb&255)/255.0f, 0.95f);
		}
	}
	if (g->mode != PG3D_MODE_COOP && g->scene == PG3D_SCENE_PLAYING) {
		for (int bi = 0; bi < PG3D_MAX_BOTS; bi++) {
			const Pg3dBot *b = &g->bots[bi];
			if (!b->active || !b->alive) continue;
			dyn_box(&db, pg_v3(b->pos.x, b->pos.y + 2.25f, b->pos.z), pg_v3(0.11f,0.11f,0.11f),
				((b->color_argb>>16)&255)/255.0f, ((b->color_argb>>8)&255)/255.0f, (b->color_argb&255)/255.0f, 0.95f);
		}
	}
	if (g->mode == PG3D_MODE_CTF) {
		for (int f = 0; f < 2; f++) {
			const Pg3dFlag *fl = &g->flags[f];
			const float fr = (f == 0) ? 0.22f : 0.98f, fg = (f == 0) ? 0.74f : 0.44f, fb = (f == 0) ? 0.97f : 0.52f;
			const float fy = fl->state == PG3D_FLAG_CARRIED ? fl->pos.y + 2.4f : fl->pos.y;
			// Base ring / pole + waving flag banner
			dyn_box(&db, pg_v3(fl->base_pos.x, fl->base_pos.y + 0.08f, fl->base_pos.z), pg_v3(0.8f, 0.08f, 0.8f), fr, fg, fb, 0.55f);
			dyn_box(&db, pg_v3(fl->pos.x, fy + 1.3f, fl->pos.z), pg_v3(0.06f, 1.3f, 0.06f), 0.92f, 0.92f, 0.92f, 1.0f);
			dyn_box(&db, pg_v3(fl->pos.x + 0.42f, fy + 2.25f, fl->pos.z), pg_v3(0.42f, 0.30f, 0.08f), fr, fg, fb, 1.0f);
		}
	}
	// Pre-evaluate every live enemy's articulated .anim pose ONCE per frame (huge 2P-4P speedup!)
	for (int i = 0; i < PG3D_MAX_ENEMIES_LIVE; i++) {
		const Pg3dEnemy *e = &g->enemies[i];
		s_enm_pose_valid[i] = e->active;
		if (!e->active) continue;
		const Pg3dEnemyDef *ed = &g->assets->enemies[e->type_idx];
		const float sink = e->alive ? 0.0f : (e->death_timer * -1.4f);
		const PgMat4 tr = pg_mat4_translate(e->pos.x, e->pos.y + sink, e->pos.z);
		const PgMat4 rt = pg_mat4_rotate_y(e->yaw);
		const PgMat4 ew = pg_mat4_mul(&tr, &rt);
		const int32_t clip = !e->alive ? 2 : (e->hit_cd > ed->time_to_hit - 0.35f ? 1 : 0);
		const float ctime = !e->alive ? e->death_timer : (e->walk_phase * 0.14f);
		pg3d_eval_rig(&ed->rig, clip, ctime, e->alive, &ew, s_enm_pose[i]);
	}
	const uint32_t dyn_v_bytes = db.vc * (uint32_t)sizeof(Pg3dVertex);
	if (db.vc > 0) write_gpu_words(sl->mem + (sl->dyn_v_off / 4u), s_dyn_v, dyn_v_bytes);
	if (db.ic > 0) write_gpu_words(sl->mem + (sl->dyn_i_off / 4u), s_dyn_i, db.ic * (uint32_t)sizeof(uint16_t));

	if (s_r.frame_num == 0) { xsdk_gpu_set_target(s_r.width, s_r.height); xsdk_gpu_resolve(address, s_r.width, s_r.height, clear_argb); }
	xsdk_gpu_set_target(s_r.width, s_r.height);

	const bool in_front = (g->scene == PG3D_SCENE_MENU || g->scene == PG3D_SCENE_LOBBY || g->scene == PG3D_SCENE_LOADING);
	if (in_front) {
		const PgVec3 center = pg_v3((lv->bounds.min_x+lv->bounds.max_x)*0.5f, (lv->bounds.min_y+lv->bounds.max_y)*0.5f, (lv->bounds.min_z+lv->bounds.max_z)*0.5f);
		const float rad = fmaxf(12.0f, fminf(34.0f, (lv->bounds.max_x - lv->bounds.min_x) * 0.28f));
		const PgVec3 eye = pg_v3(center.x + cosf(g->menu_cam_angle) * rad, lv->player_spawn.y + 9.0f, center.z + sinf(g->menu_cam_angle) * rad);
		const PgMat4 view = pg3d_lh_look_dir(eye, pg_v3_sub(pg_v3(center.x, lv->player_spawn.y + 1.5f, center.z), eye), pg_v3(0,1,0));
		const PgMat4 proj = pg3d_lh_perspective(62.0f * (PG_PI/180.0f), (float)s_r.width / (float)s_r.height, 0.2f, 220.0f);
		const PgMat4 vp_mat = pg_mat4_mul(&proj, &view);
		const PgViewport full = { 0, 0, s_r.width, s_r.height };
		render_viewport_world(g, lv, &vp_mat, &proj, full, -1, NULL, dyn_v_bytes, db.ic, sl, fog_params, fog_color);
	} else {
		for (int32_t p = 0; p < g->local_players; p++) {
			const Pg3dPlayer *pl = &g->players[p];
			const PgViewport vp = pg_mp_viewport(p, g->local_players, s_r.width, s_r.height);
			const PgMat4 view = pg3d_lh_look_dir(pg_v3(pl->pos.x, pl->pos.y + 1.56f, pl->pos.z), pg3d_lh_forward(pl->yaw, pl->pitch), pg_v3(0,1,0));
			const PgMat4 proj = pg3d_lh_perspective(68.0f * (PG_PI/180.0f), (float)vp.w / (float)(vp.h ? vp.h : 1), 0.12f, 180.0f);
			const PgMat4 vp_mat = pg_mat4_mul(&proj, &view);
			render_viewport_world(g, lv, &vp_mat, &proj, vp, p, pl, dyn_v_bytes, db.ic, sl, fog_params, fog_color);
		}
	}

	build_hud(g, pads, fps);
	xsdk_gpu_set_viewport(0, 0, (float)s_r.width, (float)s_r.height, 0, 1);
	xsdk_gpu_set_scissor(0, 0, s_r.width, s_r.height);
	xsdk_gpu_set_depth_stencil(&s_r.depth_off);
	xsdk_gpu_set_blend(&s_r.blend_alpha);
	xsdk_gpu_set_raster(&s_r.cull_none);
	const float sc_push[4] = { 2.0f / (float)s_r.width, -2.0f / (float)s_r.height, -1.0f, 1.0f };

	if (s_hcol_count > 0) {
		uint32_t vc = 0, ic = 0;
		for (uint32_t i = 0; i < s_hcol_count; i++) {
			const HudColQuad *q = &s_hcol_q[i];
			const float a = ((q->argb>>24)&255)/255.0f, r = ((q->argb>>16)&255)/255.0f, gr = ((q->argb>>8)&255)/255.0f, b = (q->argb&255)/255.0f;
			const uint16_t bi = (uint16_t)vc;
			s_hcol_v[vc++] = (HudColVert){ q->x, q->y, 0, r, gr, b, a };
			s_hcol_v[vc++] = (HudColVert){ q->x+q->w, q->y, 0, r, gr, b, a };
			s_hcol_v[vc++] = (HudColVert){ q->x+q->w, q->y+q->h, 0, r, gr, b, a };
			s_hcol_v[vc++] = (HudColVert){ q->x, q->y+q->h, 0, r, gr, b, a };
			s_hcol_i[ic++] = bi; s_hcol_i[ic++] = bi+1; s_hcol_i[ic++] = bi+2;
			s_hcol_i[ic++] = bi; s_hcol_i[ic++] = bi+2; s_hcol_i[ic++] = bi+3;
		}
		write_gpu_words(sl->mem + (sl->hcol_v_off/4u), s_hcol_v, vc*(uint32_t)sizeof(HudColVert));
		write_gpu_words(sl->mem + (sl->hcol_i_off/4u), s_hcol_i, ic*(uint32_t)sizeof(uint16_t));
		xsdk_gpu_set_shaders(&s_r.hud_vs, &s_r.hud_ps);
		xsdk_built_shader_set_literals(&hud_vert);
		xsdk_built_shader_set_literals(&hud_frag);
		xsdk_gpu_set_vertex_constants(HUD_VERT_PUSH, sc_push, HUD_VERT_PUSH_REGISTERS);
		xsdk_gpu_set_vertices(0, xsdk_gpu_address(sl->mem) + sl->hcol_v_off, vc*(uint32_t)sizeof(HudColVert));
		xsdk_gpu_draw_indexed(XSDK_PRIMITIVE_TRIANGLE_LIST, xsdk_gpu_address(sl->mem) + sl->hcol_i_off, ic, false);
	}
	if (s_ui_count > 0) {
		uint32_t vc = 0, ic = 0;
		for (uint32_t i = 0; i < s_ui_count; i++) {
			const UiTexQuad *q = &s_ui_q[i];
			const float a = ((q->argb>>24)&255)/255.0f, r = ((q->argb>>16)&255)/255.0f, gr = ((q->argb>>8)&255)/255.0f, b = (q->argb&255)/255.0f;
			const uint16_t bi = (uint16_t)vc;
			s_ui_v[vc++] = (Pg3dVertex){ q->x, q->y, 0, r, gr, b, a, q->u0, q->v0 };
			s_ui_v[vc++] = (Pg3dVertex){ q->x+q->w, q->y, 0, r, gr, b, a, q->u1, q->v0 };
			s_ui_v[vc++] = (Pg3dVertex){ q->x+q->w, q->y+q->h, 0, r, gr, b, a, q->u1, q->v1 };
			s_ui_v[vc++] = (Pg3dVertex){ q->x, q->y+q->h, 0, r, gr, b, a, q->u0, q->v1 };
			s_ui_i[ic++] = bi; s_ui_i[ic++] = bi+1; s_ui_i[ic++] = bi+2;
			s_ui_i[ic++] = bi; s_ui_i[ic++] = bi+2; s_ui_i[ic++] = bi+3;
		}
		write_gpu_words(sl->mem + (sl->uitex_v_off/4u), s_ui_v, vc*(uint32_t)sizeof(Pg3dVertex));
		write_gpu_words(sl->mem + (sl->uitex_i_off/4u), s_ui_i, ic*(uint32_t)sizeof(uint16_t));
		xsdk_gpu_set_shaders(&s_r.uitex_vs, &s_r.uitex_ps);
		xsdk_built_shader_set_literals(&ui_tex_vert);
		xsdk_built_shader_set_literals(&ui_tex_frag);
		xsdk_gpu_set_vertex_constants(UI_TEX_VERT_PUSH, sc_push, UI_TEX_VERT_PUSH_REGISTERS);
		xsdk_gpu_set_vertices(0, xsdk_gpu_address(sl->mem) + sl->uitex_v_off, vc*(uint32_t)sizeof(Pg3dVertex));
		for (uint32_t i = 0; i < s_ui_count; i++) {
			const UiTexQuad *q = &s_ui_q[i];
			xsdk_gpu_set_scissor(q->clip.x, q->clip.y, q->clip.w, q->clip.h);
			xsdk_gpu_set_texture(0, &s_r.ui_tex[q->tex_idx], &s_r.samp_clamp);
			xsdk_gpu_draw_indexed(XSDK_PRIMITIVE_TRIANGLE_LIST, xsdk_gpu_address(sl->mem) + sl->uitex_i_off + i*6u*(uint32_t)sizeof(uint16_t), 6, false);
		}
	}
	if (s_txt_count > 0) {
		uint32_t vc = 0, ic = 0;
		for (uint32_t i = 0; i < s_txt_count; i++) {
			const HudTextItem *ti = &s_txt[i];
			s_txt_i_start[i] = ic;
			const float a = ((ti->argb>>24)&255)/255.0f, r = ((ti->argb>>16)&255)/255.0f, gr = ((ti->argb>>8)&255)/255.0f, b = (ti->argb&255)/255.0f;
			const float sc = (float)(ti->scale ? ti->scale : 1u);
			const char *p = ti->text;
			int32_t cx = ti->x;
			while (*p) {
				const uint32_t cp = pg3d_utf8_next(&p);
				uint8_t rows[10];
				pg3d_glyph_rows(cp, rows);
				for (int row = 0; row < 10; row++) {
					if (!rows[row]) continue;
					for (int col = 0; col < 5; col++) {
						if ((rows[row] & (1 << (4 - col))) && (vc + 4 <= PG3D_FONT_MAX_QUADS * 4)) {
							const float px = (float)cx + (float)col * sc;
							const float py = (float)ti->y + (float)(row - 2) * sc;
							const uint16_t bi = (uint16_t)vc;
							s_font_v[vc++] = (HudColVert){ px, py, 0, r, gr, b, a };
							s_font_v[vc++] = (HudColVert){ px + sc, py, 0, r, gr, b, a };
							s_font_v[vc++] = (HudColVert){ px + sc, py + sc, 0, r, gr, b, a };
							s_font_v[vc++] = (HudColVert){ px, py + sc, 0, r, gr, b, a };
							s_font_i[ic++] = bi; s_font_i[ic++] = bi+1; s_font_i[ic++] = bi+2;
							s_font_i[ic++] = bi; s_font_i[ic++] = bi+2; s_font_i[ic++] = bi+3;
						}
					}
				}
				cx += (int32_t)(6.0f * sc);
			}
			s_txt_i_count[i] = ic - s_txt_i_start[i];
		}
		if (ic > 0) {
			write_gpu_words(sl->mem + (sl->font_v_off/4u), s_font_v, vc*(uint32_t)sizeof(HudColVert));
			write_gpu_words(sl->mem + (sl->font_i_off/4u), s_font_i, ic*(uint32_t)sizeof(uint16_t));
			xsdk_gpu_set_shaders(&s_r.hud_vs, &s_r.hud_ps);
			xsdk_built_shader_set_literals(&hud_vert);
			xsdk_built_shader_set_literals(&hud_frag);
			xsdk_gpu_set_vertex_constants(HUD_VERT_PUSH, sc_push, HUD_VERT_PUSH_REGISTERS);
			xsdk_gpu_set_vertices(0, xsdk_gpu_address(sl->mem) + sl->font_v_off, vc*(uint32_t)sizeof(HudColVert));
			for (uint32_t i = 0; i < s_txt_count; i++) {
				if (s_txt_i_count[i] == 0) continue;
				xsdk_gpu_set_scissor(s_txt[i].clip.x, s_txt[i].clip.y, s_txt[i].clip.w, s_txt[i].clip.h);
				xsdk_gpu_draw_indexed(XSDK_PRIMITIVE_TRIANGLE_LIST,
					xsdk_gpu_address(sl->mem) + sl->font_i_off + s_txt_i_start[i] * (uint32_t)sizeof(uint16_t),
					s_txt_i_count[i], false);
			}
		}
	}
	xsdk_gpu_resolve(address, s_r.width, s_r.height, clear_argb);
	sl->fence = xsdk_gpu_fence(); sl->fence_valid = true;
	xsdk_present_end();
	s_r.frame_num++;
	return true;
}
