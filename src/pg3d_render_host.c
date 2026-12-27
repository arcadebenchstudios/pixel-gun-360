#define GL_GLEXT_PROTOTYPES
#include "src/pg3d_render.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <GL/gl.h>
#include <GL/glext.h>
#include <SDL2/SDL.h>

#include "engine/filesystem/pg_io.h"
#include "game/multiplayer/pg_multiplayer.h"
#include "src/pg3d_anim.h"
#include "src/pg3d_audio.h"
#include "src/pg3d_font.h"
#include "src/pg3d_loc.h"

static bool s_quit = false;
static uint32_t s_w = 1280, s_h = 720;
static SDL_Window *s_win = NULL;
static SDL_GLContext s_gl = NULL;
static const char *s_shot_path = NULL;
static int32_t s_shot_frame = -1;
static int32_t s_frame_num = 0;
static bool s_headless_shot = false;
static bool s_mouse_grab = false;

static GLuint s_white_tex = 0;
static GLuint s_ui_tex[PG3D_MAX_UI_TEX];
static GLuint s_skin_tex[PG3D_MAX_SKINS];
static GLuint s_wpn_tex[PG3D_MAX_WEAPONS][4];
static uint32_t s_wpn_tex_count[PG3D_MAX_WEAPONS];
static GLuint s_enm_tex[PG3D_MAX_ENEMY_TYPES][4];
static uint32_t s_enm_tex_count[PG3D_MAX_ENEMY_TYPES];
static GLuint s_player_tex[4];
static uint32_t s_player_tex_count = 0;
static GLuint *s_lvl_tex = NULL;
static uint32_t s_lvl_tex_count = 0;
static GLuint *s_lvl_lm = NULL;
static uint32_t s_lvl_lm_count = 0;

typedef struct { PgVec3 bmin, bmax, center, size; } MeshBounds;
static MeshBounds s_wpn_bounds[PG3D_MAX_WEAPONS];

void pg3d_host_set_screenshot(const char *path, int32_t target_frame) { s_shot_path = path; s_shot_frame = target_frame; }
void pg3d_host_set_window_only(bool headless_shot) { s_headless_shot = headless_shot; }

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

static GLuint upload_gl_tex(const Pg3dTextureData *td, bool wrap, bool linear)
{
	GLuint id = 0;
	glGenTextures(1, &id);
	glBindTexture(GL_TEXTURE_2D, id);
	const uint32_t n = td->width * td->height;
	uint8_t *rgba = (uint8_t *)malloc(n * 4u);
	for (uint32_t i = 0; i < n; i++) {
		const uint32_t c = td->argb[i];
		rgba[i * 4 + 0] = (uint8_t)((c >> 16) & 255u);
		rgba[i * 4 + 1] = (uint8_t)((c >> 8) & 255u);
		rgba[i * 4 + 2] = (uint8_t)(c & 255u);
		rgba[i * 4 + 3] = (uint8_t)((c >> 24) & 255u);
	}
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap ? GL_REPEAT : GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap ? GL_REPEAT : GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, linear ? GL_LINEAR : GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, linear ? GL_LINEAR : GL_NEAREST);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, (GLsizei)td->width, (GLsizei)td->height, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
	free(rgba);
	return id;
}

static void free_gl_arr(GLuint *arr, uint32_t n)
{
	for (uint32_t i = 0; i < n; i++) if (arr[i]) { glDeleteTextures(1, &arr[i]); arr[i] = 0; }
}

bool pg3d_render_upload_level(const Pg3dAssets *assets)
{
	if (s_lvl_tex) { free_gl_arr(s_lvl_tex, s_lvl_tex_count); free(s_lvl_tex); s_lvl_tex = NULL; }
	if (s_lvl_lm) { free_gl_arr(s_lvl_lm, s_lvl_lm_count); free(s_lvl_lm); s_lvl_lm = NULL; }
	s_lvl_tex_count = 0; s_lvl_lm_count = 0;
	const Pg3dLevel *lv = &assets->active_level;
	if (!lv->loaded) return false;
	s_lvl_tex_count = lv->tex_count;
	s_lvl_tex = lv->tex_count ? (GLuint *)calloc(lv->tex_count, sizeof(GLuint)) : NULL;
	for (uint32_t i = 0; i < lv->tex_count; i++)
		s_lvl_tex[i] = upload_gl_tex(&lv->textures[i], true, false);
	s_lvl_lm_count = lv->lm_count;
	s_lvl_lm = lv->lm_count ? (GLuint *)calloc(lv->lm_count, sizeof(GLuint)) : NULL;
	for (uint32_t i = 0; i < lv->lm_count; i++)
		s_lvl_lm[i] = upload_gl_tex(&lv->lightmaps[i], false, true);
	return true;
}

bool pg3d_render_init(const Pg3dAssets *assets)
{
	if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) < 0) {
		pg_log("host_gl: SDL_Init failed: %s", SDL_GetError());
		return false;
	}
	SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
	SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
	s_win = SDL_CreateWindow("Pixel Gun 3D 2.7/2.8 — Xbox 360 Port (Host Preview)",
		SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, (int)s_w, (int)s_h, SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN);
	if (!s_win) { pg_log("host_gl: window failed: %s", SDL_GetError()); return false; }
	s_gl = SDL_GL_CreateContext(s_win);
	if (!s_gl) { pg_log("host_gl: GL context failed: %s", SDL_GetError()); return false; }
	SDL_GL_SetSwapInterval(1);

	uint32_t wpx[4] = { 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu };
	Pg3dTextureData wtd = { 2, 2, wpx };
	s_white_tex = upload_gl_tex(&wtd, false, false);

	for (uint32_t i = 0; i < assets->ui_count; i++)
		s_ui_tex[i] = upload_gl_tex(&assets->ui[i].tex, false, true);
	for (uint32_t i = 0; i < assets->skin_count; i++)
		s_skin_tex[i] = upload_gl_tex(&assets->skins[i].tex, true, false);
	for (uint32_t i = 0; i < assets->weapon_count; i++) {
		s_wpn_tex_count[i] = assets->weapons[i].tex_count < 4 ? assets->weapons[i].tex_count : 4;
		for (uint32_t t = 0; t < s_wpn_tex_count[i]; t++)
			s_wpn_tex[i][t] = upload_gl_tex(&assets->weapons[i].textures[t], true, false);
		s_wpn_bounds[i] = compute_bounds(assets->weapons[i].batches, assets->weapons[i].batch_count);
	}
	for (uint32_t i = 0; i < assets->enemy_count; i++) {
		s_enm_tex_count[i] = assets->enemies[i].rig.tex_count < 4 ? assets->enemies[i].rig.tex_count : 4;
		for (uint32_t t = 0; t < s_enm_tex_count[i]; t++)
			s_enm_tex[i][t] = upload_gl_tex(&assets->enemies[i].rig.textures[t], true, false);
	}
	s_player_tex_count = assets->player_rig.tex_count < 4 ? assets->player_rig.tex_count : 4;
	for (uint32_t t = 0; t < s_player_tex_count; t++)
		s_player_tex[t] = upload_gl_tex(&assets->player_rig.textures[t], true, false);
	return true;
}

void pg3d_render_shutdown(void)
{
	if (s_lvl_tex) { free_gl_arr(s_lvl_tex, s_lvl_tex_count); free(s_lvl_tex); s_lvl_tex = NULL; }
	if (s_lvl_lm) { free_gl_arr(s_lvl_lm, s_lvl_lm_count); free(s_lvl_lm); s_lvl_lm = NULL; }
	free_gl_arr(s_player_tex, 4);
	for (uint32_t i = 0; i < PG3D_MAX_ENEMY_TYPES; i++) free_gl_arr(s_enm_tex[i], 4);
	for (uint32_t i = 0; i < PG3D_MAX_WEAPONS; i++) free_gl_arr(s_wpn_tex[i], 4);
	free_gl_arr(s_skin_tex, PG3D_MAX_SKINS);
	free_gl_arr(s_ui_tex, PG3D_MAX_UI_TEX);
	if (s_white_tex) { glDeleteTextures(1, &s_white_tex); s_white_tex = 0; }
	if (s_gl) { SDL_GL_DeleteContext(s_gl); s_gl = NULL; }
	if (s_win) { SDL_DestroyWindow(s_win); s_win = NULL; }
	SDL_Quit();
}

void pg3d_render_size(uint32_t *w, uint32_t *h) { if (w) *w = s_w; if (h) *h = s_h; }
bool pg3d_render_should_quit(void) { return s_quit; }

static void draw_batches_gl(const Pg3dBatch *batches, uint32_t count, const GLuint *tex_arr, uint32_t tex_count, GLuint override_tex, bool red_flash)
{
	for (uint32_t bi = 0; bi < count; bi++) {
		const Pg3dBatch *bt = &batches[bi];
		if (!bt->index_count || !bt->vert_count) continue;
		GLuint tx = override_tex ? override_tex : (bt->tex_idx < tex_count ? tex_arr[bt->tex_idx] : s_white_tex);
		glBindTexture(GL_TEXTURE_2D, red_flash ? s_white_tex : tx);
		glBegin(GL_TRIANGLES);
		for (uint32_t i = 0; i < bt->index_count; i++) {
			const Pg3dVertex *v = &bt->verts[bt->indices[i]];
			if (red_flash) glColor4f(1.0f, 0.22f, 0.18f, 1.0f);
			else glColor4f(v->r, v->g, v->b, v->a);
			glTexCoord2f(v->u, v->v);
			glVertex3f(v->x, v->y, v->z);
		}
		glEnd();
	}
}

static void draw_level_batches_gl(const Pg3dLevel *lv)
{
	for (uint32_t bi = 0; bi < lv->batch_count; bi++) {
		const Pg3dLevelBatch *bt = &lv->batches[bi];
		if (!bt->index_count || !bt->vert_count) continue;
		const bool has_lm = (bt->lm_idx >= 0 && (uint32_t)bt->lm_idx < s_lvl_lm_count);
		glActiveTexture(GL_TEXTURE0);
		glEnable(GL_TEXTURE_2D);
		glBindTexture(GL_TEXTURE_2D, bt->tex_idx < s_lvl_tex_count ? s_lvl_tex[bt->tex_idx] : s_white_tex);

		glActiveTexture(GL_TEXTURE1);
		if (has_lm) {
			glEnable(GL_TEXTURE_2D);
			glBindTexture(GL_TEXTURE_2D, s_lvl_lm[bt->lm_idx]);
			glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
		} else {
			glDisable(GL_TEXTURE_2D);
		}

		glBegin(GL_TRIANGLES);
		for (uint32_t i = 0; i < bt->index_count; i++) {
			const Pg3dLevelVertex *v = &bt->verts[bt->indices[i]];
			glColor4f(v->r, v->g, v->b, v->a);
			glMultiTexCoord2f(GL_TEXTURE0, v->u, v->v);
			if (has_lm) glMultiTexCoord2f(GL_TEXTURE1, v->u2, v->v2);
			glVertex3f(v->x, v->y, v->z);
		}
		glEnd();
	}
	glActiveTexture(GL_TEXTURE1);
	glDisable(GL_TEXTURE_2D);
	glActiveTexture(GL_TEXTURE0);
}

static void draw_rig_gl(const Pg3dRig *rig, int32_t clip_idx, float time, bool loop,
	const PgMat4 *view, const PgMat4 *entity_world,
	const GLuint *tex_arr, uint32_t tex_count, GLuint override_tex, bool red_flash)
{
	PgMat4 pw[PG3D_MAX_PARTS];
	pg3d_eval_rig(rig, clip_idx, time, loop, entity_world, pw);
	const uint32_t n = rig->part_count < PG3D_MAX_PARTS ? rig->part_count : PG3D_MAX_PARTS;
	for (uint32_t i = 0; i < n; i++) {
		if (rig->parts[i].batch_count == 0) continue;
		const PgMat4 mv = pg_mat4_mul(view, &pw[i]);
		glLoadMatrixf(mv.m);
		draw_batches_gl(rig->parts[i].batches, rig->parts[i].batch_count, tex_arr, tex_count, override_tex, red_flash);
	}
}

static void draw_box_gl(PgVec3 c, PgVec3 h, float r, float g, float b, float a)
{
	glBindTexture(GL_TEXTURE_2D, s_white_tex);
	const float x0 = c.x - h.x, x1 = c.x + h.x;
	const float y0 = c.y - h.y, y1 = c.y + h.y;
	const float z0 = c.z - h.z, z1 = c.z + h.z;
	static const int faces[6][4] = { {0,1,2,3}, {5,4,7,6}, {4,0,3,7}, {1,5,6,2}, {3,2,6,7}, {4,5,1,0} };
	static const float sh[6] = { 0.90f, 0.85f, 0.80f, 0.88f, 1.0f, 0.65f };
	const float cr[8][3] = { {x0,y0,z0},{x1,y0,z0},{x1,y1,z0},{x0,y1,z0},{x0,y0,z1},{x1,y0,z1},{x1,y1,z1},{x0,y1,z1} };
	glBegin(GL_QUADS);
	for (int f = 0; f < 6; f++) {
		glColor4f(r*sh[f], g*sh[f], b*sh[f], a);
		for (int k = 0; k < 4; k++) glVertex3fv(cr[faces[f][k]]);
	}
	glEnd();
}

static void load_lh_proj_gl(float fov_y_rad, float aspect, float zn, float zf)
{
	const float t = 1.0f / tanf(fov_y_rad * 0.5f);
	float m[16] = { 0 };
	m[0]  = t / (aspect > 0.01f ? aspect : 1.0f);
	m[5]  = t;
	m[10] = (zf + zn) / (zf - zn);
	m[11] = 1.0f;
	m[14] = -(2.0f * zf * zn) / (zf - zn);
	glMatrixMode(GL_PROJECTION);
	glLoadMatrixf(m);
}

static void draw_ui_tex_gl(const Pg3dAssets *a, const char *key, float x, float y, float w, float h, uint32_t argb)
{
	const int32_t idx = pg3d_ui_find(a, key);
	if (idx < 0) return;
	glBindTexture(GL_TEXTURE_2D, s_ui_tex[idx]);
	glColor4f(((argb >> 16) & 255u) / 255.0f, ((argb >> 8) & 255u) / 255.0f, (argb & 255u) / 255.0f, ((argb >> 24) & 255u) / 255.0f);
	glBegin(GL_QUADS);
	glTexCoord2f(0, 0); glVertex2f(x, y);
	glTexCoord2f(1, 0); glVertex2f(x + w, y);
	glTexCoord2f(1, 1); glVertex2f(x + w, y + h);
	glTexCoord2f(0, 1); glVertex2f(x, y + h);
	glEnd();
}

static void draw_rect_gl(float x, float y, float w, float h, uint32_t argb)
{
	glBindTexture(GL_TEXTURE_2D, s_white_tex);
	glColor4f(((argb >> 16) & 255u) / 255.0f, ((argb >> 8) & 255u) / 255.0f, (argb & 255u) / 255.0f, ((argb >> 24) & 255u) / 255.0f);
	glBegin(GL_QUADS);
	glVertex2f(x, y); glVertex2f(x + w, y); glVertex2f(x + w, y + h); glVertex2f(x, y + h);
	glEnd();
}

static void draw_text_gl(float x, float y, float sc, uint32_t argb, const char *fmt, ...)
{
	char buf[192];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	glBindTexture(GL_TEXTURE_2D, s_white_tex);
	glColor4f(((argb >> 16) & 255u) / 255.0f, ((argb >> 8) & 255u) / 255.0f, (argb & 255u) / 255.0f, ((argb >> 24) & 255u) / 255.0f);
	glBegin(GL_QUADS);
	const char *p = buf;
	float cx = x;
	while (*p) {
		const uint32_t cp = pg3d_utf8_next(&p);
		uint8_t rows[10];
		pg3d_glyph_rows(cp, rows);
		for (int r = 0; r < 10; r++) {
			if (!rows[r]) continue;
			for (int c = 0; c < 5; c++) {
				if (rows[r] & (1 << (4 - c))) {
					const float px = cx + c * sc;
					const float py = y + (r - 2) * sc;
					glVertex2f(px, py); glVertex2f(px + sc, py); glVertex2f(px + sc, py + sc); glVertex2f(px, py + sc);
				}
			}
		}
		cx += 6.0f * sc;
	}
	glEnd();
}

static void pump_events(void)
{
	SDL_Event ev;
	while (SDL_PollEvent(&ev)) {
		if (ev.type == SDL_QUIT) s_quit = true;
		else if (ev.type == SDL_KEYDOWN || ev.type == SDL_KEYUP) {
			const bool down = (ev.type == SDL_KEYDOWN);
			if (ev.key.keysym.sym == SDLK_ESCAPE && down) { s_mouse_grab = false; SDL_SetRelativeMouseMode(SDL_FALSE); }
			int act = -1;
			switch (ev.key.keysym.sym) {
				case SDLK_w: act = 0; break;
				case SDLK_s: act = 1; break;
				case SDLK_a: act = 2; break;
				case SDLK_d: act = 3; break;
				case SDLK_SPACE: act = 4; break;
				case SDLK_r: act = 5; break;
				case SDLK_e: act = 6; break;
				case SDLK_q: act = 7; break;
				case SDLK_f: act = 8; break;
				case SDLK_RETURN: act = 9; break;
				case SDLK_UP: act = 11; break;
				case SDLK_DOWN: act = 12; break;
				case SDLK_LEFT: act = 13; break;
				case SDLK_RIGHT: act = 14; break;
				default: break;
			}
			if (act >= 0) pg_input_host_feed_event(act, down);
		} else if (ev.type == SDL_MOUSEBUTTONDOWN && !s_mouse_grab && !s_headless_shot) {
			s_mouse_grab = true; SDL_SetRelativeMouseMode(SDL_TRUE);
		} else if (ev.type == SDL_MOUSEMOTION && s_mouse_grab) {
			const Uint32 mb = SDL_GetMouseState(NULL, NULL);
			pg_input_host_feed_mouse((float)ev.motion.xrel, (float)ev.motion.yrel, (mb & SDL_BUTTON_LMASK) != 0, (mb & SDL_BUTTON_RMASK) != 0);
		}
	}
}

static void save_ppm(const char *path)
{
	uint8_t *px = (uint8_t *)malloc(s_w * s_h * 3u);
	glPixelStorei(GL_PACK_ALIGNMENT, 1);
	glReadPixels(0, 0, (GLsizei)s_w, (GLsizei)s_h, GL_RGB, GL_UNSIGNED_BYTE, px);
	FILE *fp = fopen(path, "wb");
	if (fp) {
		fprintf(fp, "P6\n%u %u\n255\n", (unsigned)s_w, (unsigned)s_h);
		for (int32_t y = (int32_t)s_h - 1; y >= 0; y--)
			fwrite(px + (uint32_t)y * s_w * 3u, 1, s_w * 3u, fp);
		fclose(fp);
		pg_log("host_gl: saved screenshot %s", path);
	}
	free(px);
}

static void render_view_world_gl(const Pg3dGame *g, const Pg3dLevel *lv, const PgMat4 *view,
	PgViewport vp, float aspect, int32_t skip_player, const Pg3dPlayer *vm_player)
{
	glViewport((GLint)vp.x, (GLint)(s_h - vp.y - vp.h), (GLsizei)vp.w, (GLsizei)vp.h);
	glScissor((GLint)vp.x, (GLint)(s_h - vp.y - vp.h), (GLsizei)vp.w, (GLsizei)vp.h);
	glEnable(GL_SCISSOR_TEST);
	glEnable(GL_DEPTH_TEST);
	glDepthRange(0.0, 1.0);
	glDepthFunc(GL_LEQUAL);
	glDisable(GL_CULL_FACE);
	glEnable(GL_TEXTURE_2D);
	glEnable(GL_ALPHA_TEST);
	glAlphaFunc(GL_GREATER, 0.25f);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

	if (lv->fog_enabled && lv->fog_end > lv->fog_start + 0.5f) {
		glEnable(GL_FOG);
		glFogi(GL_FOG_MODE, GL_LINEAR);
		const float fc[4] = { lv->fog_color[0], lv->fog_color[1], lv->fog_color[2], 1.0f };
		glFogfv(GL_FOG_COLOR, fc);
		glFogf(GL_FOG_START, lv->fog_start);
		glFogf(GL_FOG_END, lv->fog_end);
	} else glDisable(GL_FOG);

	load_lh_proj_gl(68.0f * (PG_PI / 180.0f), aspect, 0.12f, 180.0f);
	glMatrixMode(GL_MODELVIEW);
	glLoadMatrixf(view->m);

	// 1. Original PG3D-2.7/2.8 Level with REAL baked EXR lightmaps!
	if (lv->loaded && s_lvl_tex)
		draw_level_batches_gl(lv);

	// 2. XZ-centered, articulated enemies playing REAL PG3D-2.7 .anim clips (walk/attack/dead)!
	for (int i = 0; i < PG3D_MAX_ENEMIES_LIVE; i++) {
		const Pg3dEnemy *e = &g->enemies[i];
		if (!e->active) continue;
		const Pg3dEnemyDef *ed = &g->assets->enemies[e->type_idx];
		const float sink = e->alive ? 0.0f : (e->death_timer * -1.4f);
		const PgMat4 tr = pg_mat4_translate(e->pos.x, e->pos.y + sink, e->pos.z);
		// Positive yaw maps local +Z forward toward (sin(yaw), 0, cos(yaw))!
		const PgMat4 rt = pg_mat4_rotate_y(e->yaw);
		const PgMat4 entity_world = pg_mat4_mul(&tr, &rt);
		const int32_t clip = !e->alive ? 2 : (e->hit_cd > ed->time_to_hit - 0.35f ? 1 : 0);
		const float ctime = !e->alive ? e->death_timer : (e->walk_phase * 0.14f);
		GLuint skin = (e->skin_idx >= 0 && (uint32_t)e->skin_idx < g->assets->skin_count) ? s_skin_tex[e->skin_idx] : 0;
		draw_rig_gl(&ed->rig, clip, ctime, e->alive, view, &entity_world,
			s_enm_tex[e->type_idx], s_enm_tex_count[e->type_idx], skin, e->hit_flash > 0.0f);
	}

	// 3. Pickups
	for (int i = 0; i < PG3D_MAX_BONUSES; i++) {
		const Pg3dBonus *b = &g->bonuses[i];
		if (!b->active) continue;
		glLoadMatrixf(view->m);
		if (b->kind == PG3D_BONUS_HEALTH)
			draw_box_gl(pg_v3(b->pos.x, b->pos.y + 0.55f + sinf(b->spin * 2.5f) * 0.12f, b->pos.z), pg_v3(0.28f,0.28f,0.28f), 1.0f,0.25f,0.30f,1.0f);
		else if (b->kind == PG3D_BONUS_AMMO)
			draw_box_gl(pg_v3(b->pos.x, b->pos.y + 0.50f + sinf(b->spin * 2.5f) * 0.12f, b->pos.z), pg_v3(0.32f,0.22f,0.24f), 0.98f,0.80f,0.22f,1.0f);
		else if (b->weapon_idx >= 0 && (uint32_t)b->weapon_idx < g->assets->weapon_count) {
			const int32_t wi = b->weapon_idx;
			const MeshBounds *mb = &s_wpn_bounds[wi];
			const float max_d = fmaxf(mb->size.x, fmaxf(mb->size.y, mb->size.z));
			const float sc = max_d > 0.01f ? 0.85f / max_d : 1.0f;
			const PgMat4 tr = pg_mat4_translate(b->pos.x, b->pos.y + 0.9f + sinf(b->spin * 2.0f) * 0.14f, b->pos.z);
			const PgMat4 rt = pg_mat4_rotate_y(b->spin);
			const PgMat4 sm = pg_mat4_scale(sc, sc, sc);
			const PgMat4 c0 = pg_mat4_translate(-mb->center.x, -mb->center.y, -mb->center.z);
			PgMat4 m = pg_mat4_mul(&sm, &c0);
			m = pg_mat4_mul(&rt, &m);
			m = pg_mat4_mul(&tr, &m);
			const PgMat4 mv = pg_mat4_mul(view, &m);
			glLoadMatrixf(mv.m);
			const Pg3dWeaponDef *wd = &g->assets->weapons[wi];
			draw_batches_gl(wd->batches, wd->batch_count, s_wpn_tex[wi], s_wpn_tex_count[wi], 0, false);
		}
	}

	glLoadMatrixf(view->m);
	if (g->portal_active && lv->portal_valid)
		draw_box_gl(pg_v3(lv->portal_pos.x, lv->portal_pos.y + 1.5f, lv->portal_pos.z), pg_v3(1.1f, 1.6f, 0.25f), 0.25f, 0.80f, 1.0f, 0.72f);

	for (int i = 0; i < PG3D_MAX_TRACERS; i++) {
		const Pg3dTracer *tr = &g->tracers[i];
		if (!tr->active) continue;
		glBindTexture(GL_TEXTURE_2D, s_white_tex);
		glLineWidth(2.0f);
		glBegin(GL_LINES);
		glColor4f(1.0f, 0.92f, 0.35f, 0.95f);
		glVertex3f(tr->a.x, tr->a.y, tr->a.z);
		glVertex3f(tr->b.x, tr->b.y, tr->b.z);
		glEnd();
	}

	// 4. REAL articulated PG3D-2.7 Player character model for other split-screen players!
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
			const uint32_t pn = g->assets->player_rig.part_count < PG3D_MAX_PARTS ? g->assets->player_rig.part_count : PG3D_MAX_PARTS;
			for (uint32_t pi = 0; pi < pn; pi++) {
				if (g->assets->player_rig.parts[pi].batch_count == 0) continue;
				const PgMat4 mv = pg_mat4_mul(view, &pw[pi]);
				glLoadMatrixf(mv.m);
				draw_batches_gl(g->assets->player_rig.parts[pi].batches, g->assets->player_rig.parts[pi].batch_count,
					s_player_tex, s_player_tex_count, 0, pl->hurt_flash > 0.15f);
			}
			if (pl->cur_weapon >= 0 && (uint32_t)pl->cur_weapon < g->assets->weapon_count) {
				const int32_t pwi = pl->cur_weapon;
				const Pg3dWeaponDef *pwd = &g->assets->weapons[pwi];
				const MeshBounds *pmb = &s_wpn_bounds[pwi];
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
				const PgMat4 wmv = pg_mat4_mul(view, &wm);
				glLoadMatrixf(wmv.m);
				draw_batches_gl(pwd->batches, pwd->batch_count, s_wpn_tex[pwi], s_wpn_tex_count[pwi], 0, pl->hurt_flash > 0.15f);
			}
			// Small floating P1-P4 team indicator diamond above head
			glLoadMatrixf(view->m);
			const float cr = (float)((pl->color_argb >> 16) & 255u) / 255.0f;
			const float cg = (float)((pl->color_argb >> 8) & 255u) / 255.0f;
			const float cb = (float)(pl->color_argb & 255u) / 255.0f;
			draw_box_gl(pg_v3(pl->pos.x, pl->pos.y + 2.25f, pl->pos.z), pg_v3(0.12f, 0.12f, 0.12f), cr, cg, cb, 0.95f);
		}
	}
	if (g->mode != PG3D_MODE_COOP && g->scene == PG3D_SCENE_PLAYING) {
		for (int bi = 0; bi < PG3D_MAX_BOTS; bi++) {
			const Pg3dBot *b = &g->bots[bi];
			if (!b->active || !b->alive) continue;
			const PgMat4 tr = pg_mat4_translate(b->pos.x, b->pos.y, b->pos.z);
			const PgMat4 rt = pg_mat4_rotate_y(b->yaw);
			const PgMat4 ew = pg_mat4_mul(&tr, &rt);
			const float sw = b->swing_timer > 0.0f ? sinf((1.0f - b->swing_timer / 0.22f) * PG_PI) : 0.0f;
			PgMat4 pw[PG3D_MAX_PARTS], hand_w;
			pg3d_eval_human_rig(&g->assets->player_rig, b->walk_phase, true, sw, &ew, pw, &hand_w);
			const uint32_t bn = g->assets->player_rig.part_count < PG3D_MAX_PARTS ? g->assets->player_rig.part_count : PG3D_MAX_PARTS;
			for (uint32_t pi = 0; pi < bn; pi++) {
				if (g->assets->player_rig.parts[pi].batch_count == 0) continue;
				const PgMat4 mv = pg_mat4_mul(view, &pw[pi]);
				glLoadMatrixf(mv.m);
				draw_batches_gl(g->assets->player_rig.parts[pi].batches, g->assets->player_rig.parts[pi].batch_count,
					s_player_tex, s_player_tex_count, 0, b->hurt_flash > 0.05f);
			}
			if (b->weapon_idx >= 0 && (uint32_t)b->weapon_idx < g->assets->weapon_count) {
				const int32_t bwi = b->weapon_idx;
				const Pg3dWeaponDef *bwd = &g->assets->weapons[bwi];
				const MeshBounds *bmb = &s_wpn_bounds[bwi];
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
				const PgMat4 wmv = pg_mat4_mul(view, &wm);
				glLoadMatrixf(wmv.m);
				draw_batches_gl(bwd->batches, bwd->batch_count, s_wpn_tex[bwi], s_wpn_tex_count[bwi], 0, b->hurt_flash > 0.05f);
			}
			glLoadMatrixf(view->m);
			draw_box_gl(pg_v3(b->pos.x, b->pos.y + 2.25f, b->pos.z), pg_v3(0.12f, 0.12f, 0.12f),
				((b->color_argb>>16)&255)/255.0f, ((b->color_argb>>8)&255)/255.0f, (b->color_argb&255)/255.0f, 0.95f);
		}
	}
	if (g->mode == PG3D_MODE_CTF) {
		glLoadMatrixf(view->m);
		for (int f = 0; f < 2; f++) {
			const Pg3dFlag *fl = &g->flags[f];
			const float fr = (f == 0) ? 0.22f : 0.98f, fg = (f == 0) ? 0.74f : 0.44f, fb = (f == 0) ? 0.97f : 0.52f;
			const float fy = fl->state == PG3D_FLAG_CARRIED ? fl->pos.y + 2.4f : fl->pos.y;
			draw_box_gl(pg_v3(fl->base_pos.x, fl->base_pos.y + 0.08f, fl->base_pos.z), pg_v3(0.8f, 0.08f, 0.8f), fr, fg, fb, 0.55f);
			draw_box_gl(pg_v3(fl->pos.x, fy + 1.3f, fl->pos.z), pg_v3(0.06f, 1.3f, 0.06f), 0.92f, 0.92f, 0.92f, 1.0f);
			draw_box_gl(pg_v3(fl->pos.x + 0.42f, fy + 2.25f, fl->pos.z), pg_v3(0.42f, 0.30f, 0.08f), fr, fg, fb, 1.0f);
		}
	}

	// 5. First-person weapon viewmodel driven by REAL .anim Shoot/Reload curves!
	if (vm_player && vm_player->alive) {
		const int32_t wi = vm_player->cur_weapon;
		const Pg3dWeaponDef *wd = &g->assets->weapons[wi];
		const MeshBounds *mb = &s_wpn_bounds[wi];
		const float max_d = fmaxf(mb->size.x, fmaxf(mb->size.y, mb->size.z));
		const bool is_knife = (wi == 9);
		const float sc = max_d > 0.01f ? (is_knife ? 0.44f : 0.56f) / max_d : 1.0f;
		float anim_kick_z = 0.0f, anim_dip_y = 0.0f;
		if (vm_player->gun_flash_timer > 0.0f && wd->shoot_key_count > 0) {
			float pos[3] = { 0 };
			pg3d_sample_pos_keys(wd->shoot_keys, wd->shoot_key_count, wd->shoot_len * 0.5f, pos);
			anim_kick_z = -0.055f + fabsf(pos[2]) * 0.02f;
		} else if (vm_player->gun_flash_timer > 0.0f) {
			anim_kick_z = -0.055f;
		}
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

		glDisable(GL_FOG);
		glDepthRange(0.0, 0.12);
		glLoadMatrixf(m.m);
		draw_batches_gl(wd->batches, wd->batch_count, s_wpn_tex[wi], s_wpn_tex_count[wi], 0, false);
		glDepthRange(0.0, 1.0);
	}
}

bool pg3d_render_frame(const Pg3dGame *g, const PgPadState pads[PG_MAX_LOCAL_PLAYERS], uint32_t fps)
{
	pump_events();
	if (s_quit) return false;

	const Pg3dAssets *a = g->assets;
	const Pg3dLevel *lv = &a->active_level;
	glClearColor(lv->loaded ? lv->fog_color[0] : 0.08f, lv->loaded ? lv->fog_color[1] : 0.11f, lv->loaded ? lv->fog_color[2] : 0.18f, 1.0f);
	glDisable(GL_SCISSOR_TEST);
	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

	const bool in_front = (g->scene == PG3D_SCENE_MENU || g->scene == PG3D_SCENE_LOBBY || g->scene == PG3D_SCENE_LOADING);
	if (in_front) {
		const PgVec3 center = pg_v3(
			(lv->bounds.min_x + lv->bounds.max_x) * 0.5f,
			(lv->bounds.min_y + lv->bounds.max_y) * 0.5f,
			(lv->bounds.min_z + lv->bounds.max_z) * 0.5f);
		const float rad = fmaxf(12.0f, fminf(34.0f, (lv->bounds.max_x - lv->bounds.min_x) * 0.28f));
		const PgVec3 eye = pg_v3(center.x + cosf(g->menu_cam_angle) * rad, lv->player_spawn.y + 9.0f, center.z + sinf(g->menu_cam_angle) * rad);
		const PgMat4 view = pg3d_lh_look_dir(eye, pg_v3_sub(pg_v3(center.x, lv->player_spawn.y + 1.5f, center.z), eye), pg_v3(0, 1, 0));
		const PgViewport full = { 0, 0, s_w, s_h };
		render_view_world_gl(g, lv, &view, full, (float)s_w / (float)s_h, -1, NULL);
	} else {
		const int32_t lc = g->local_players;
		for (int32_t p = 0; p < lc; p++) {
			const Pg3dPlayer *pl = &g->players[p];
			const PgViewport vp = pg_mp_viewport(p, lc, s_w, s_h);
			const PgVec3 eye = pg_v3(pl->pos.x, pl->pos.y + 1.56f, pl->pos.z);
			const PgMat4 view = pg3d_lh_look_dir(eye, pg3d_lh_forward(pl->yaw, pl->pitch), pg_v3(0, 1, 0));
			render_view_world_gl(g, lv, &view, vp, (float)vp.w / (float)(vp.h ? vp.h : 1), p, pl);
		}
	}

	// 2D UI overlay
	glViewport(0, 0, (GLsizei)s_w, (GLsizei)s_h);
	glDisable(GL_SCISSOR_TEST);
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_FOG);
	glDisable(GL_ALPHA_TEST);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glMatrixMode(GL_PROJECTION); glLoadIdentity(); glOrtho(0, s_w, s_h, 0, -1, 1);
	glMatrixMode(GL_MODELVIEW); glLoadIdentity();

	const Pg3dStrings *tr = pg3d_loc_get(g->lang);
	if (g->scene == PG3D_SCENE_MENU) {
		draw_rect_gl(0, 0, (float)s_w, (float)s_h, 0x90000000u);
		draw_ui_tex_gl(a, "splash", s_w * 0.5f - 280.0f, 32.0f, 560.0f, 210.0f, 0xFFFFFFFFu);
		draw_ui_tex_gl(a, "best_score", s_w * 0.5f - 140.0f, 256.0f, 280.0f, 56.0f, 0xFFFFFFFFu);
		draw_text_gl(s_w * 0.5f - 20.0f, 274.0f, 2.5f, 0xFFFFD840u, "%d", g->best_score);
		char lang_item[64];
		snprintf(lang_item, sizeof(lang_item), tr->menu_lang_fmt, tr->lang_name);
		const char *items[5] = { tr->menu_play, tr->menu_local, pg3d_audio_is_enabled() ? tr->audio_on : tr->audio_off, lang_item, tr->menu_quit };
		for (int i = 0; i < 5; i++) {
			draw_rect_gl(s_w * 0.5f - 200.0f, 332.0f + i * 56.0f, 400.0f, 46.0f, g->menu_cursor == i ? 0xDD1E3A5Fu : 0xAA111827u);
			draw_text_gl(s_w * 0.5f - 170.0f, 347.0f + i * 56.0f, 2.0f, 0xFFFFFFFFu, "%s", items[i]);
		}
		draw_ui_tex_gl(a, "start_btn", s_w * 0.5f + 224.0f, 332.0f, 180.0f, 80.0f, 0xFFFFFFFFu);
		draw_text_gl(40.0f, (float)s_h - 36.0f, 1.6f, 0xFFE2E8F0u,
			tr->menu_footer_fmt, a->level_count, (unsigned)a->weapon_count, (unsigned)fps);
	} else if (g->scene == PG3D_SCENE_LOBBY) {
		draw_rect_gl(0, 0, (float)s_w, (float)s_h, 0xB8080D16u);
		draw_text_gl(80, 44, 3.2f, 0xFF38BDF8u, "%s", tr->lobby_title);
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
			draw_rect_gl(72.0f, 112.0f + i * 54.0f, 708.0f, 44.0f, sel ? 0xDD1E3A5Fu : 0xAA0F172Au);
			draw_text_gl(92.0f, 126.0f + i * 54.0f, 1.9f, sel ? 0xFFFFFFFFu : 0xFFCBD5E1u, "%s", labels[i]);
			draw_text_gl(360.0f, 126.0f + i * 54.0f, 1.9f, sel ? 0xFFFFD840u : 0xFF94A3B8u, "%s", vals[i]);
		}
		for (int p = 0; p < 4; p++) {
			draw_rect_gl(820.0f, 120.0f + p * 98.0f, 392.0f, 84.0f, p < g->local_players ? 0xCC1E293Bu : 0x660F172Au);
			draw_rect_gl(820.0f, 120.0f + p * 98.0f, 10.0f, 84.0f, g->players[p].color_argb);
			draw_text_gl(844, 134 + p * 98, 2.2f, p < g->local_players ? 0xFFFFFFFFu : 0xFF64748Bu, tr->player_pad_fmt, p + 1, p + 1);
			draw_text_gl(844, 168 + p * 98, 1.5f, pads[p].connected ? 0xFF4ADE80u : 0xFFFBBF24u,
				p < g->local_players ? (pads[p].connected ? tr->pad_ready : tr->pad_plug) : tr->pad_inactive);
		}
	} else if (g->scene == PG3D_SCENE_LOADING) {
		char key[24];
		snprintf(key, sizeof(key), "load_%d", (g->current_level < 7 ? g->current_level + 1 : 1));
		draw_ui_tex_gl(a, key, 0, 0, (float)s_w, (float)s_h, 0xFFFFFFFFu);
		draw_rect_gl(0, (float)s_h - 64.0f, (float)s_w, 64.0f, 0xB0000000u);
		draw_text_gl(40, (float)s_h - 42.0f, 2.2f, 0xFFFFFFFFu, tr->loading_fmt,
			pg3d_loc_map_name(g->lang, a->levels[g->current_level].name), g->local_players, g->pvp_mode ? "PVP" : "CO-OP");
	} else {
		const int32_t lc = g->local_players;
		for (int32_t p = 0; p < lc; p++) {
			const Pg3dPlayer *pl = &g->players[p];
			const PgViewport vp = pg_mp_viewport(p, lc, s_w, s_h);
			const float sc = (lc <= 1) ? 1.0f : (lc == 2 ? 0.80f : 0.65f);
			const float cs = 36.0f * sc;
			draw_ui_tex_gl(a, "aim", vp.x + vp.w * 0.5f - cs * 0.5f, vp.y + vp.h * 0.5f - cs * 0.5f, cs, cs, 0xE0FFFFFFu);
			const float hs = 28.0f * sc;
			for (int h = 0; h < pl->health; h++)
				draw_ui_tex_gl(a, "heart", vp.x + 12.0f + h * (hs + 3.0f), vp.y + 10.0f, hs, hs, 0xFFFFFFFFu);
			draw_ui_tex_gl(a, "score_base", vp.x + vp.w - 190.0f * sc, vp.y + 8.0f, 180.0f * sc, 54.0f * sc, 0xE0FFFFFFu);
			if (g->mode == PG3D_MODE_CTF) {
				const int sec = (int)(g->match_timer > 0.0f ? g->match_timer : 0.0f);
				draw_text_gl(vp.x + vp.w - 180.0f * sc, vp.y + 34.0f * sc, 1.7f * sc, 0xFF38BDF8u,
					tr->hud_ctf_fmt, g->team_score[0], g->team_score[1], sec / 60, sec % 60);
			} else if (g->mode == PG3D_MODE_DM) {
				const int sec = (int)(g->match_timer > 0.0f ? g->match_timer : 0.0f);
				draw_text_gl(vp.x + vp.w - 178.0f * sc, vp.y + 34.0f * sc, 1.8f * sc, 0xFFFFD840u,
					tr->hud_dm_fmt, pl->kills, sec / 60, sec % 60);
			} else {
				if (g->portal_active)
					draw_text_gl(vp.x + vp.w - 182.0f * sc, vp.y + 34.0f * sc, 1.6f * sc, 0xFF38BDF8u, "%s", tr->portal_open);
				else
					draw_text_gl(vp.x + vp.w - 170.0f * sc, vp.y + 34.0f * sc, 1.9f * sc, 0xFFFFFFFFu,
						tr->hud_coop_fmt, pg3d_enemies_to_kill(g) - g->dead_zombies, g->score);
			}
			char wkey[24];
			snprintf(wkey, sizeof(wkey), "wpn_%d", pl->cur_weapon + 1);
			draw_ui_tex_gl(a, wkey, vp.x + vp.w - 148.0f * sc, vp.y + vp.h - 72.0f * sc, 132.0f * sc, 60.0f * sc, 0xFFFFFFFFu);
			const Pg3dWeaponDef *wd = &a->weapons[pl->cur_weapon];
			if (!wd->is_melee) {
				draw_ui_tex_gl(a, "ammo_icon", vp.x + 12.0f, vp.y + vp.h - 48.0f * sc, 36.0f * sc, 36.0f * sc, 0xFFFFFFFFu);
				draw_text_gl(vp.x + 54.0f * sc, vp.y + vp.h - 38.0f * sc, 2.2f * sc, 0xFFFFF59Du,
					"%d/%d", pl->clip[pl->cur_weapon], pl->backpack[pl->cur_weapon]);
			} else {
				draw_text_gl(vp.x + 14.0f, vp.y + vp.h - 36.0f * sc, 2.0f * sc, 0xFFFFFFFFu, "%s", pg3d_loc_weapon_name(g->lang, wd->name));
			}
			draw_text_gl(vp.x + 14.0f, vp.y + 46.0f * sc, 1.7f * sc, pl->color_argb,
				"P%d %s %s", p + 1, pg3d_loc_map_name(g->lang, lv->name), pg3d_loc_weapon_name(g->lang, wd->name));
			if (pl->reload_timer > 0.0f)
				draw_text_gl(vp.x + vp.w * 0.5f - pg3d_utf8_strlen(tr->reloading) * 5.5f * sc, vp.y + vp.h * 0.62f, 2.0f * sc, 0xFFFFD840u, "%s", tr->reloading);
		}
		if (g->event_timer > 0.0f) {
			const char *bmsg = pg3d_loc_banner(g->lang, g->event_banner);
			draw_rect_gl(s_w * 0.5f - 230.0f, 66.0f, 460.0f, 36.0f, 0xB00F172Au);
			draw_text_gl(s_w * 0.5f - pg3d_utf8_strlen(bmsg) * 6.0f, 75.0f, 2.0f, 0xFFFFD840u, "%s", bmsg);
		}
		if (lc >= 2) draw_rect_gl(0, s_h * 0.5f - 2.0f, (float)s_w, 4.0f, 0xFF000000u);
		if (lc >= 3) draw_rect_gl(s_w * 0.5f - 2.0f, lc == 3 ? s_h * 0.5f : 0, 4.0f, lc == 3 ? s_h * 0.5f : (float)s_h, 0xFF000000u);
		if (g->scene == PG3D_SCENE_PAUSED) {
			draw_ui_tex_gl(a, "pause_bg", 0, 0, (float)s_w, (float)s_h, 0xC0FFFFFFu);
			draw_ui_tex_gl(a, "pause_title", s_w * 0.5f - 180.0f, 100.0f, 360.0f, 80.0f, 0xFFFFFFFFu);
			char lang_item[64];
			snprintf(lang_item, sizeof(lang_item), tr->menu_lang_fmt, tr->lang_name);
			const char *pi[5] = { tr->pause_resume, pg3d_audio_is_enabled() ? tr->audio_on : tr->audio_off, lang_item, tr->pause_restart, tr->pause_menu };
			for (int i = 0; i < 5; i++) {
				draw_rect_gl(s_w * 0.5f - 200.0f, 210.0f + i * 58.0f, 400.0f, 48.0f, g->pause_cursor == i ? 0xDD1E3A5Fu : 0xAA0F172Au);
				draw_text_gl(s_w * 0.5f - 170.0f, 226.0f + i * 58.0f, 2.0f, 0xFFFFFFFFu, "%s", pi[i]);
			}
		} else if (g->scene == PG3D_SCENE_GAMEOVER) {
			draw_ui_tex_gl(a, "gameover", 0, 0, (float)s_w, (float)s_h, 0xF0FFFFFFu);
			draw_text_gl(s_w * 0.5f - 130.0f, 500.0f, 3.0f, 0xFFFFD840u, tr->gameover_score_fmt, g->score);
		} else if (g->scene == PG3D_SCENE_RESULTS) {
			draw_rect_gl(0, 0, (float)s_w, (float)s_h, 0xD0080D16u);
			const char *win = g->mode == PG3D_MODE_CTF
				? (g->winner_team == 0 ? tr->win_blue : (g->winner_team == 1 ? tr->win_red : tr->win_draw))
				: tr->match_complete;
			draw_text_gl(s_w * 0.5f - pg3d_utf8_strlen(win) * 9.0f, 140.0f, 3.0f, g->winner_team == 0 ? 0xFF38BDF8u : 0xFFFB7185u, "%s", win);
			if (g->mode == PG3D_MODE_CTF)
				draw_text_gl(s_w * 0.5f - 180.0f, 220.0f, 3.0f, 0xFFFFFFFFu, tr->results_ctf_fmt, g->team_score[0], g->team_score[1]);
			for (int p = 0; p < g->local_players; p++)
				draw_text_gl(s_w * 0.5f - 190.0f, 300.0f + p * 36.0f, 2.0f, g->players[p].color_argb,
					tr->results_player_fmt, p + 1, g->players[p].kills, g->players[p].deaths);
			draw_text_gl(s_w * 0.5f - pg3d_utf8_strlen(tr->results_hint) * 6.0f, 540.0f, 2.0f, 0xFFFFD840u, "%s", tr->results_hint);
		}
	}
	(void)fps;

	if (s_shot_path && s_frame_num == s_shot_frame) {
		glFinish();
		save_ppm(s_shot_path);
		s_shot_path = NULL;
	}
	SDL_GL_SwapWindow(s_win);
	s_frame_num++;
	return true;
}
