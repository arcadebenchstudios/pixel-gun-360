#ifndef PG3D_RENDER_H
#define PG3D_RENDER_H

#include <math.h>
#include <stdbool.h>
#include <stdint.h>

#include "engine/core/pg_math.h"
#include "engine/input/pg_input.h"
#include "src/pg3d_data.h"
#include "src/pg3d_sim.h"

// Shared Unity Left-Handed Y-up (+Z forward) camera math matching pg3d_sim.c verbatim.
static inline PgVec3 pg3d_lh_forward(float yaw, float pitch)
{
	const float cp = cosf(pitch);
	return pg_v3(sinf(yaw) * cp, sinf(pitch), cosf(yaw) * cp);
}

static inline PgVec3 pg3d_lh_right_flat(float yaw)
{
	return pg_v3(cosf(yaw), 0.0f, -sinf(yaw));
}

static inline PgMat4 pg3d_lh_look_dir(PgVec3 eye, PgVec3 dir, PgVec3 up)
{
	const PgVec3 f = pg_v3_norm(dir);
	PgVec3 r = pg_v3_cross(up, f);
	if (pg_v3_len(r) < 1e-5f)
		r = pg_v3(1.0f, 0.0f, 0.0f);
	else
		r = pg_v3_norm(r);
	const PgVec3 u = pg_v3_cross(f, r);

	PgMat4 m = pg_mat4_identity();
	m.m[0] = r.x;  m.m[4] = r.y;  m.m[8]  = r.z;  m.m[12] = -pg_v3_dot(r, eye);
	m.m[1] = u.x;  m.m[5] = u.y;  m.m[9]  = u.z;  m.m[13] = -pg_v3_dot(u, eye);
	m.m[2] = f.x;  m.m[6] = f.y;  m.m[10] = f.z;  m.m[14] = -pg_v3_dot(f, eye);
	m.m[3] = 0.0f; m.m[7] = 0.0f; m.m[11] = 0.0f; m.m[15] = 1.0f;
	return m;
}

// Left-handed perspective projection, D3D/Xenos depth range [0..1] (clip.w = +z_eye).
static inline PgMat4 pg3d_lh_perspective(float fov_y_rad, float aspect, float zn, float zf)
{
	const float t = 1.0f / tanf(fov_y_rad * 0.5f);
	PgMat4 m = { { 0 } };
	m.m[0]  = t / (aspect > 0.01f ? aspect : 1.0f);
	m.m[5]  = t;
	m.m[10] = zf / (zf - zn);
	m.m[11] = 1.0f;
	m.m[14] = -(zn * zf) / (zf - zn);
	return m;
}

static inline uint32_t pg3d_argb_from_rgb_f(float r, float g, float b)
{
	const uint32_t ri = (uint32_t)(pg_clampf(r, 0.0f, 1.0f) * 255.0f + 0.5f);
	const uint32_t gi = (uint32_t)(pg_clampf(g, 0.0f, 1.0f) * 255.0f + 0.5f);
	const uint32_t bi = (uint32_t)(pg_clampf(b, 0.0f, 1.0f) * 255.0f + 0.5f);
	return 0xFF000000u | (ri << 16) | (gi << 8) | bi;
}

bool pg3d_render_init(const Pg3dAssets *assets);
void pg3d_render_shutdown(void);
bool pg3d_render_upload_level(const Pg3dAssets *assets);
bool pg3d_render_frame(const Pg3dGame *g, const PgPadState pads[PG_MAX_LOCAL_PLAYERS], uint32_t fps);
void pg3d_render_size(uint32_t *w, uint32_t *h);
bool pg3d_render_should_quit(void);

#endif
