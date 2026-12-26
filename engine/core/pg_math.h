#ifndef PG_MATH_H
#define PG_MATH_H

#include <math.h>
#include <stdint.h>

#include "engine/core/pg_types.h"

static const float PG_PI = 3.14159265358979323846f;

static inline float pg_clampf(float v, float lo, float hi)
{
	return v < lo ? lo : (v > hi ? hi : v);
}

static inline int32_t pg_clampi(int32_t v, int32_t lo, int32_t hi)
{
	return v < lo ? lo : (v > hi ? hi : v);
}

static inline float pg_lerpf(float a, float b, float t)
{
	return a + (b - a) * t;
}

static inline float pg_absf(float v)
{
	return v < 0.0f ? -v : v;
}

static inline PgVec3 pg_v3(float x, float y, float z)
{
	PgVec3 v = { x, y, z };
	return v;
}

static inline PgVec3 pg_v3_add(PgVec3 a, PgVec3 b)
{
	return pg_v3(a.x + b.x, a.y + b.y, a.z + b.z);
}

static inline PgVec3 pg_v3_sub(PgVec3 a, PgVec3 b)
{
	return pg_v3(a.x - b.x, a.y - b.y, a.z - b.z);
}

static inline PgVec3 pg_v3_scale(PgVec3 a, float s)
{
	return pg_v3(a.x * s, a.y * s, a.z * s);
}

static inline float pg_v3_dot(PgVec3 a, PgVec3 b)
{
	return a.x * b.x + a.y * b.y + a.z * b.z;
}

static inline PgVec3 pg_v3_cross(PgVec3 a, PgVec3 b)
{
	return pg_v3(
		a.y * b.z - a.z * b.y,
		a.z * b.x - a.x * b.z,
		a.x * b.y - a.y * b.x
	);
}

static inline float pg_v3_len_sq(PgVec3 a)
{
	return a.x * a.x + a.y * a.y + a.z * a.z;
}

static inline float pg_v3_len(PgVec3 a)
{
	return sqrtf(pg_v3_len_sq(a));
}

static inline PgVec3 pg_v3_norm(PgVec3 a)
{
	const float len = pg_v3_len(a);
	if (len < 1e-6f)
		return pg_v3(0.0f, 0.0f, 0.0f);
	const float inv = 1.0f / len;
	return pg_v3(a.x * inv, a.y * inv, a.z * inv);
}

static inline float pg_wrap_angle(float a)
{
	while (a > PG_PI) a -= 2.0f * PG_PI;
	while (a < -PG_PI) a += 2.0f * PG_PI;
	return a;
}

// Forward direction for right-handed Y-up: yaw=0 looks along -Z, +yaw turns left (CCW from top).
static inline PgVec3 pg_forward(float yaw, float pitch)
{
	const float cp = cosf(pitch);
	return pg_v3(-sinf(yaw) * cp, sinf(pitch), -cosf(yaw) * cp);
}

static inline PgVec3 pg_right_flat(float yaw)
{
	return pg_v3(cosf(yaw), 0.0f, -sinf(yaw));
}

static inline PgVec3 pg_forward_flat(float yaw)
{
	return pg_v3(-sinf(yaw), 0.0f, -cosf(yaw));
}

static inline PgMat4 pg_mat4_identity(void)
{
	PgMat4 r = { { 1,0,0,0,  0,1,0,0,  0,0,1,0,  0,0,0,1 } };
	return r;
}

static inline PgMat4 pg_mat4_mul(const PgMat4 *a, const PgMat4 *b)
{
	PgMat4 out;
	for (int col = 0; col < 4; col++) {
		for (int row = 0; row < 4; row++) {
			float s = 0.0f;
			for (int k = 0; k < 4; k++)
				s += a->m[k * 4 + row] * b->m[col * 4 + k];
			out.m[col * 4 + row] = s;
		}
	}
	return out;
}

static inline PgMat4 pg_mat4_translate(float x, float y, float z)
{
	PgMat4 r = pg_mat4_identity();
	r.m[12] = x;
	r.m[13] = y;
	r.m[14] = z;
	return r;
}

static inline PgMat4 pg_mat4_scale(float x, float y, float z)
{
	PgMat4 r = pg_mat4_identity();
	r.m[0] = x;
	r.m[5] = y;
	r.m[10] = z;
	return r;
}

static inline PgMat4 pg_mat4_rotate_y(float a)
{
	const float c = cosf(a);
	const float s = sinf(a);
	PgMat4 r = pg_mat4_identity();
	r.m[0] = c;
	r.m[2] = -s;
	r.m[8] = s;
	r.m[10] = c;
	return r;
}

static inline PgMat4 pg_mat4_rotate_x(float a)
{
	const float c = cosf(a);
	const float s = sinf(a);
	PgMat4 r = pg_mat4_identity();
	r.m[5] = c;
	r.m[6] = s;
	r.m[9] = -s;
	r.m[10] = c;
	return r;
}

static inline PgMat4 pg_mat4_rotate_z(float a)
{
	const float c = cosf(a);
	const float s = sinf(a);
	PgMat4 r = pg_mat4_identity();
	r.m[0] = c;
	r.m[1] = s;
	r.m[4] = -s;
	r.m[5] = c;
	return r;
}

// Perspective matrix matching Xenos/D3D clip space: depth 0 (near) to 1 (far), Y up.
// On host OpenGL backend, depth maps cleanly too (or host converts z in shader / glDepthRange).
static inline PgMat4 pg_mat4_perspective(float fov_rad, float aspect, float z_near, float z_far)
{
	const float f = 1.0f / tanf(fov_rad * 0.5f);
	const float fz = z_far / (z_near - z_far);
	PgMat4 r = { {
		f / aspect, 0, 0, 0,
		0, f, 0, 0,
		0, 0, fz, -1.0f,
		0, 0, z_near * fz, 0
	} };
	return r;
}

static inline PgMat4 pg_mat4_look_dir(PgVec3 eye, PgVec3 dir, PgVec3 up_hint)
{
	const PgVec3 f = pg_v3_norm(dir);
	const PgVec3 s = pg_v3_norm(pg_v3_cross(f, up_hint));
	const PgVec3 u = pg_v3_cross(s, f);
	PgMat4 r = { {
		s.x, u.x, -f.x, 0,
		s.y, u.y, -f.y, 0,
		s.z, u.z, -f.z, 0,
		-pg_v3_dot(s, eye), -pg_v3_dot(u, eye), pg_v3_dot(f, eye), 1.0f
	} };
	return r;
}

// Deterministic xorshift32 PRNG (avoids rand() global state issues and differs predictably per seed).
static inline uint32_t pg_rng_next(uint32_t *state)
{
	uint32_t x = *state ? *state : 0xA341316Cu;
	x ^= x << 13;
	x ^= x >> 17;
	x ^= x << 5;
	*state = x;
	return x;
}

static inline float pg_rng_float(uint32_t *state)
{
	return (float)(pg_rng_next(state) & 0x00FFFFFFu) / 16777216.0f;
}

static inline float pg_rng_range(uint32_t *state, float lo, float hi)
{
	return lo + (hi - lo) * pg_rng_float(state);
}

#endif
