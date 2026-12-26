#ifndef PG3D_ANIM_H
#define PG3D_ANIM_H

#include <math.h>
#include <stdint.h>
#include <string.h>

#include "engine/core/pg_math.h"
#include "src/pg3d_data.h"

// Builds a column-major TRS matrix from Unity (pos, quaternion xyzw, scale).
static inline PgMat4 pg3d_mat4_trs(const float p[3], const float q[4], const float s[3])
{
	float x = q[0], y = q[1], z = q[2], w = q[3];
	const float n = sqrtf(x*x + y*y + z*z + w*w);
	if (n > 1e-6f) { const float inv = 1.0f / n; x *= inv; y *= inv; z *= inv; w *= inv; }
	else { x = y = z = 0.0f; w = 1.0f; }

	const float xx = x*x, yy = y*y, zz = z*z;
	const float xy = x*y, xz = x*z, yz = y*z;
	const float wx = w*x, wy = w*y, wz = w*z;

	PgMat4 m = { { 0 } };
	m.m[0]  = (1.0f - 2.0f*(yy + zz)) * s[0];
	m.m[1]  = (2.0f*(xy + wz))        * s[0];
	m.m[2]  = (2.0f*(xz - wy))        * s[0];
	m.m[4]  = (2.0f*(xy - wz))        * s[1];
	m.m[5]  = (1.0f - 2.0f*(xx + zz)) * s[1];
	m.m[6]  = (2.0f*(yz + wx))        * s[1];
	m.m[8]  = (2.0f*(xz + wy))        * s[2];
	m.m[9]  = (2.0f*(yz - wx))        * s[2];
	m.m[10] = (1.0f - 2.0f*(xx + yy)) * s[2];
	m.m[12] = p[0];
	m.m[13] = p[1];
	m.m[14] = p[2];
	m.m[15] = 1.0f;
	return m;
}

static inline void pg3d_quat_slerp(const float a[4], const float b_in[4], float t, float out[4])
{
	float b[4] = { b_in[0], b_in[1], b_in[2], b_in[3] };
	float dot = a[0]*b[0] + a[1]*b[1] + a[2]*b[2] + a[3]*b[3];
	if (dot < 0.0f) {
		dot = -dot;
		b[0] = -b[0]; b[1] = -b[1]; b[2] = -b[2]; b[3] = -b[3];
	}
	if (dot > 0.9995f) {
		for (int i = 0; i < 4; i++) out[i] = a[i] + (b[i] - a[i]) * t;
	} else {
		const float theta = acosf(dot);
		const float st = sinf(theta);
		const float wa = sinf((1.0f - t) * theta) / st;
		const float wb = sinf(t * theta) / st;
		for (int i = 0; i < 4; i++) out[i] = a[i] * wa + b[i] * wb;
	}
	const float n = sqrtf(out[0]*out[0] + out[1]*out[1] + out[2]*out[2] + out[3]*out[3]);
	if (n > 1e-6f) { const float inv = 1.0f / n; for (int i = 0; i < 4; i++) out[i] *= inv; }
}

static inline void pg3d_sample_pos_keys(const Pg3dPosKey *keys, uint32_t count, float time, float out[3])
{
	if (count == 0) return;
	if (count == 1 || time <= keys[0].t) {
		out[0] = keys[0].x; out[1] = keys[0].y; out[2] = keys[0].z; return;
	}
	for (uint32_t i = 0; i + 1 < count; i++) {
		if (time <= keys[i + 1].t) {
			const float dt = keys[i + 1].t - keys[i].t;
			const float f = dt > 1e-5f ? (time - keys[i].t) / dt : 0.0f;
			out[0] = keys[i].x + (keys[i + 1].x - keys[i].x) * f;
			out[1] = keys[i].y + (keys[i + 1].y - keys[i].y) * f;
			out[2] = keys[i].z + (keys[i + 1].z - keys[i].z) * f;
			return;
		}
	}
	out[0] = keys[count - 1].x; out[1] = keys[count - 1].y; out[2] = keys[count - 1].z;
}

static inline void pg3d_sample_rot_keys(const Pg3dRotKey *keys, uint32_t count, float time, float out[4])
{
	if (count == 0) return;
	if (count == 1 || time <= keys[0].t) {
		out[0] = keys[0].x; out[1] = keys[0].y; out[2] = keys[0].z; out[3] = keys[0].w; return;
	}
	for (uint32_t i = 0; i + 1 < count; i++) {
		if (time <= keys[i + 1].t) {
			const float dt = keys[i + 1].t - keys[i].t;
			const float f = dt > 1e-5f ? (time - keys[i].t) / dt : 0.0f;
			const float a[4] = { keys[i].x, keys[i].y, keys[i].z, keys[i].w };
			const float b[4] = { keys[i + 1].x, keys[i + 1].y, keys[i + 1].z, keys[i + 1].w };
			pg3d_quat_slerp(a, b, f, out);
			return;
		}
	}
	out[0] = keys[count - 1].x; out[1] = keys[count - 1].y; out[2] = keys[count - 1].z; out[3] = keys[count - 1].w;
}

// Evaluates hierarchical TRS pose for an articulated rig using an original PG3D-2.7 .anim clip!
// world_root centers the rig on (0,0,0) feet-grounded via rig->root_off (FIXES the 13.5m-81.5m lever arm bug!).
static inline void pg3d_eval_rig(const Pg3dRig *rig, int32_t clip_idx, float time, bool loop,
	const PgMat4 *entity_world, PgMat4 *out_part_world)
{
	const uint32_t n = rig->part_count < PG3D_MAX_PARTS ? rig->part_count : PG3D_MAX_PARTS;
	const Pg3dAnimClip *cl = (clip_idx >= 0 && (uint32_t)clip_idx < rig->clip_count) ? &rig->clips[clip_idx] : NULL;
	float t = time;
	if (cl && cl->duration > 0.01f) {
		if (loop) {
			t = fmodf(t, cl->duration);
			if (t < 0.0f) t += cl->duration;
		} else if (t > cl->duration) t = cl->duration;
		else if (t < 0.0f) t = 0.0f;
	}

	// part[0] is already zeroed to local (0,0,0) in tools/pg3d_convert_v2.py, so rotate right around entity feet!
	const PgMat4 base = *entity_world;

	for (uint32_t i = 0; i < n; i++) {
		const Pg3dPart *pt = &rig->parts[i];
		float pos[3] = { pt->pos[0], pt->pos[1], pt->pos[2] };
		float rot[4] = { pt->rot[0], pt->rot[1], pt->rot[2], pt->rot[3] };
		if (cl) {
			for (uint32_t k = 0; k < cl->track_count; k++) {
				const Pg3dAnimTrack *tr = &cl->tracks[k];
				if (tr->part_idx == i) {
					if (tr->pos_count > 0 && pt->parent >= 2) // keep root/Body grounded at entity pos!
						pg3d_sample_pos_keys(tr->pos_keys, tr->pos_count, t, pos);
					if (tr->rot_count > 0)
						pg3d_sample_rot_keys(tr->rot_keys, tr->rot_count, t, rot);
					break;
				}
			}
		}
		const PgMat4 local = pg3d_mat4_trs(pos, rot, pt->scale);
		if (pt->parent >= 0 && (uint32_t)pt->parent < i)
			out_part_world[i] = pg_mat4_mul(&out_part_world[pt->parent], &local);
		else
			out_part_world[i] = pg_mat4_mul(&base, &local);
	}
}

// Human FPS locomotion & weapon-holding pose for player_rig (replaces Zombie_Walk.anim shamble!).
// Returns exact right-hand grip world matrix in *out_hand_world so weapons sit IN the hand without floating.
static inline void pg3d_eval_human_rig(const Pg3dRig *rig, float walk_phase, bool moving,
	float weapon_swing, const PgMat4 *entity_world,
	PgMat4 *out_part_world, PgMat4 *out_hand_world)
{
	pg3d_eval_rig(rig, -1, 0.0f, false, entity_world, out_part_world);
	if (rig->part_count < 8) {
		if (out_hand_world) {
			const PgMat4 ho = pg_mat4_translate(0.375f, 1.25f, 0.50f);
			*out_hand_world = pg_mat4_mul(entity_world, &ho);
		}
		return;
	}

	// Uniform mesh scale derived from Body001 (part[2]) rest matrix relative to entity_world (~1.5874f)
	const float sc = pg_v3_len(pg_v3(
		rig->parts[2].scale[0] * rig->parts[1].scale[0] * rig->parts[0].scale[0], 0.0f, 0.0f));
	const float limb_sc = (sc > 0.1f) ? sc : 1.5874f;
	const float stride = moving ? sinf(walk_phase * 0.55f) : 0.0f;

	// Standard limb mesh axis: local +Z = shoulder/hip cap (+Y), local -Z = hand/foot end (-Y)
	const PgMat4 base_y = pg_mat4_rotate_y(-PG_PI * 0.5f);
	const PgMat4 base_x = pg_mat4_rotate_x(-PG_PI * 0.5f);
	const PgMat4 base_rot = pg_mat4_mul(&base_y, &base_x);
	const PgMat4 base_sm = pg_mat4_scale(limb_sc, limb_sc, limb_sc);
	const PgMat4 limb_local = pg_mat4_mul(&base_rot, &base_sm);

	// Right arm [4]: raised forward level to aim weapon straight along +Z (not zombie arms!)
	const float arm_r_pitch = -1.42f - weapon_swing * 0.65f + (moving ? stride * 0.06f : 0.0f);
	const PgMat4 r_tr = pg_mat4_translate(0.375f, 1.375f, 0.0f);
	const PgMat4 r_rx = pg_mat4_rotate_x(arm_r_pitch);
	const PgMat4 r_ent = pg_mat4_mul(&r_tr, &r_rx);
	const PgMat4 r_mesh = pg_mat4_mul(&r_ent, &limb_local);
	out_part_world[4] = pg_mat4_mul(entity_world, &r_mesh);

	// Exact right-hand world matrix: palm sits ~0.55m down the right arm from shoulder, upright for weapon grip
	if (out_hand_world) {
		const PgMat4 hand_down = pg_mat4_translate(0.0f, -0.55f, 0.0f);
		const PgMat4 hand_unpitch = pg_mat4_rotate_x(1.42f + weapon_swing * 0.45f);
		PgMat4 h_ent = pg_mat4_mul(&r_ent, &hand_down);
		h_ent = pg_mat4_mul(&h_ent, &hand_unpitch);
		*out_hand_world = pg_mat4_mul(entity_world, &h_ent);
	}

	// Right leg [5]
	const PgMat4 lr_tr = pg_mat4_translate(0.125f, 0.625f, 0.0f);
	const PgMat4 lr_rx = pg_mat4_rotate_x(-stride * 0.58f);
	const PgMat4 lr_ent = pg_mat4_mul(&lr_tr, &lr_rx);
	const PgMat4 lr_mesh = pg_mat4_mul(&lr_ent, &limb_local);
	out_part_world[5] = pg_mat4_mul(entity_world, &lr_mesh);

	// Left arm [6]: hangs naturally at the side with smooth counter-stride swing
	const PgMat4 al_tr = pg_mat4_translate(-0.375f, 1.375f, 0.0f);
	const PgMat4 al_rx = pg_mat4_rotate_x(stride * 0.42f);
	const PgMat4 al_ent = pg_mat4_mul(&al_tr, &al_rx);
	const PgMat4 al_mesh = pg_mat4_mul(&al_ent, &limb_local);
	out_part_world[6] = pg_mat4_mul(entity_world, &al_mesh);

	// Left leg [7]
	const PgMat4 ll_tr = pg_mat4_translate(-0.125f, 0.625f, 0.0f);
	const PgMat4 ll_rx = pg_mat4_rotate_x(stride * 0.58f);
	const PgMat4 ll_ent = pg_mat4_mul(&ll_tr, &ll_rx);
	const PgMat4 ll_mesh = pg_mat4_mul(&ll_ent, &limb_local);
	out_part_world[7] = pg_mat4_mul(entity_world, &ll_mesh);
}

#endif
