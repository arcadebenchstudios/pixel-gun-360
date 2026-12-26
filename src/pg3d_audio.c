#include "src/pg3d_audio.h"

#include <string.h>

#include "engine/core/pg_math.h"
#include "engine/filesystem/pg_io.h"

#ifdef __XSDK__
#include "xsdk/audio.h"
#include "xsdk/kernel.h"
#include "xsdk/thread.h"
#elif defined(PG_USE_SDL2)
#include <SDL2/SDL.h>
#endif

enum {
	PG3D_OUT_RATE = 48000,
	PG3D_MAX_VOICES = 16,
	PG3D_SFX_Q = 32,
	PG3D_FEEDER_STACK = 64 * 1024,
};

typedef struct {
	int32_t clip_id;
	float vol;
	float pan;
} SfxEv;

typedef struct {
	bool active;
	int32_t clip_id;
	double pos;
	float vol_l;
	float vol_r;
} Voice;

static const Pg3dAssets *s_assets;
static SfxEv s_q[PG3D_SFX_Q];
static uint32_t s_qw, s_qr;
static int32_t s_enabled = 1;
static int32_t s_music_id = -1;
static float s_music_vol = 0.40f;
#if defined(__XSDK__) || defined(PG_USE_SDL2)
static double s_music_pos = 0.0;
#endif
static Voice s_voices[PG3D_MAX_VOICES];
static bool s_started;

#ifdef __XSDK__
static HANDLE s_feeder;
#elif defined(PG_USE_SDL2)
static SDL_AudioDeviceID s_sdl_dev;
#endif

static inline float sample_clip_linear(const Pg3dAudioClip *c, double pos)
{
	if (!c || !c->pcm || c->samples == 0) return 0.0f;
	const uint32_t i0 = (uint32_t)pos;
	if (i0 >= c->samples) return 0.0f;
	const uint32_t i1 = (i0 + 1u < c->samples) ? (i0 + 1u) : i0;
	const float frac = (float)(pos - (double)i0);
	const float s0 = (float)c->pcm[i0] / 32768.0f;
	const float s1 = (float)c->pcm[i1] / 32768.0f;
	return s0 + (s1 - s0) * frac;
}

#if defined(__XSDK__) || defined(PG_USE_SDL2)
static void drain_sfx(void)
{
	uint32_t r = __atomic_load_n(&s_qr, __ATOMIC_RELAXED);
	const uint32_t w = __atomic_load_n(&s_qw, __ATOMIC_ACQUIRE);
	while (r != w) {
		const SfxEv ev = s_q[r % PG3D_SFX_Q];
		r++;
		if (!s_assets || ev.clip_id < 0 || (uint32_t)ev.clip_id >= s_assets->audio_count)
			continue;
		int slot = -1;
		double max_pos = -1.0;
		for (int i = 0; i < PG3D_MAX_VOICES; i++) {
			if (!s_voices[i].active) { slot = i; break; }
			if (s_voices[i].pos > max_pos) { max_pos = s_voices[i].pos; slot = i; }
		}
		if (slot >= 0) {
			const float p = pg_clampf(ev.pan, -1.0f, 1.0f);
			s_voices[slot].active = true;
			s_voices[slot].clip_id = ev.clip_id;
			s_voices[slot].pos = 0.0;
			s_voices[slot].vol_l = ev.vol * pg_clampf(1.0f - p * 0.5f, 0.25f, 1.0f);
			s_voices[slot].vol_r = ev.vol * pg_clampf(1.0f + p * 0.5f, 0.25f, 1.0f);
		}
	}
	__atomic_store_n(&s_qr, r, __ATOMIC_RELEASE);
}

static void mix_stereo(float *out_l, float *out_r, uint32_t frames)
{
	drain_sfx();
	const bool en = __atomic_load_n(&s_enabled, __ATOMIC_RELAXED) != 0;
	const int32_t mid = __atomic_load_n(&s_music_id, __ATOMIC_RELAXED);
	const Pg3dAudioClip *mus = (s_assets && mid >= 0 && (uint32_t)mid < s_assets->audio_count) ? &s_assets->audio[mid] : NULL;
	static int32_t prev_mid = -1;
	if (mid != prev_mid) {
		s_music_pos = 0.0;
		prev_mid = mid;
	}

	for (uint32_t i = 0; i < frames; i++) {
		float l = 0.0f, r = 0.0f;
		if (en && s_assets) {
			if (mus && mus->samples > 0) {
				const float m = sample_clip_linear(mus, s_music_pos) * s_music_vol;
				l += m;
				r += m;
				s_music_pos += (double)mus->rate / (double)PG3D_OUT_RATE;
				if (s_music_pos >= (double)mus->samples)
					s_music_pos -= (double)mus->samples;
			}
			for (int v = 0; v < PG3D_MAX_VOICES; v++) {
				Voice *vo = &s_voices[v];
				if (!vo->active) continue;
				const Pg3dAudioClip *c = &s_assets->audio[vo->clip_id];
				const float s = sample_clip_linear(c, vo->pos);
				l += s * vo->vol_l;
				r += s * vo->vol_r;
				vo->pos += (double)c->rate / (double)PG3D_OUT_RATE;
				if (vo->pos >= (double)c->samples)
					vo->active = false;
			}
		}
		out_l[i] = pg_clampf(l, -0.95f, 0.95f);
		out_r[i] = pg_clampf(r, -0.95f, 0.95f);
	}
}
#endif

#ifdef __XSDK__
static uint32_t audio_feeder(void *ctx)
{
	(void)ctx;
	float l[XSDK_AUDIO_FRAME_SAMPLES];
	float r[XSDK_AUDIO_FRAME_SAMPLES];
	for (;;) {
		float *frame = NULL;
		const NTSTATUS st = xsdk_audio_next_frame(100, &frame);
		if (st == STATUS_IO_TIMEOUT) continue;
		if (st != STATUS_SUCCESS) return 0;
		mix_stereo(l, r, XSDK_AUDIO_FRAME_SAMPLES);
		volatile float *out = frame;
		for (uint32_t i = 0; i < XSDK_AUDIO_FRAME_SAMPLES; i++) {
			out[XSDK_AUDIO_FRONT_LEFT * XSDK_AUDIO_FRAME_SAMPLES + i] = l[i];
			out[XSDK_AUDIO_FRONT_RIGHT * XSDK_AUDIO_FRAME_SAMPLES + i] = r[i];
			out[2 * XSDK_AUDIO_FRAME_SAMPLES + i] = (l[i] + r[i]) * 0.15f;
			out[3 * XSDK_AUDIO_FRAME_SAMPLES + i] = 0.0f;
			out[4 * XSDK_AUDIO_FRAME_SAMPLES + i] = l[i] * 0.18f;
			out[5 * XSDK_AUDIO_FRAME_SAMPLES + i] = r[i] * 0.18f;
		}
		xsdk_audio_queue_frame();
	}
}
#elif defined(PG_USE_SDL2)
static void sdl_cb(void *ud, Uint8 *stream, int len)
{
	(void)ud;
	const uint32_t frames = (uint32_t)(len / (int)(2 * sizeof(float)));
	float *dst = (float *)stream;
	float l[512], r[512];
	uint32_t done = 0;
	while (done < frames) {
		const uint32_t ch = (frames - done > 512) ? 512 : (frames - done);
		mix_stereo(l, r, ch);
		for (uint32_t i = 0; i < ch; i++) {
			dst[(done + i) * 2 + 0] = l[i];
			dst[(done + i) * 2 + 1] = r[i];
		}
		done += ch;
	}
}
#endif

bool pg3d_audio_init(const Pg3dAssets *assets)
{
	s_assets = assets;
	memset(s_voices, 0, sizeof(s_voices));
	s_qw = s_qr = 0;
	s_music_id = -1;
	s_started = false;
#ifdef __XSDK__
	NTSTATUS st = xsdk_audio_open(8);
	if (!NT_SUCCESS(st)) {
		pg_log("audio: xsdk_audio_open failed: 0x%08X", (unsigned)st);
		return false;
	}
	st = xsdk_thread_create(&s_feeder, PG3D_FEEDER_STACK, audio_feeder, NULL);
	if (!NT_SUCCESS(st)) {
		pg_log("audio: feeder thread failed: 0x%08X", (unsigned)st);
		xsdk_audio_close();
		return false;
	}
	s_started = true;
	return true;
#elif defined(PG_USE_SDL2)
	if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) return false;
	SDL_AudioSpec want = { 0 };
	want.freq = PG3D_OUT_RATE;
	want.format = AUDIO_F32SYS;
	want.channels = 2;
	want.samples = 512;
	want.callback = sdl_cb;
	s_sdl_dev = SDL_OpenAudioDevice(NULL, 0, &want, NULL, 0);
	if (!s_sdl_dev) return false;
	SDL_PauseAudioDevice(s_sdl_dev, 0);
	s_started = true;
	return true;
#else
	s_started = true;
	return true;
#endif
}

void pg3d_audio_shutdown(void)
{
	if (!s_started) return;
#ifdef __XSDK__
	(void)xsdk_audio_close();
	if (s_feeder) {
		const int64_t t = -50000000;
		(void)NtWaitForSingleObjectEx(s_feeder, USER_MODE, 0, &t);
		(void)NtClose(s_feeder);
		s_feeder = 0;
	}
#elif defined(PG_USE_SDL2)
	if (s_sdl_dev) { SDL_CloseAudioDevice(s_sdl_dev); s_sdl_dev = 0; }
#endif
	s_started = false;
}

void pg3d_audio_play_sfx(int32_t clip_id, float volume, float pan)
{
	if (!s_assets || clip_id < 0 || (uint32_t)clip_id >= s_assets->audio_count) return;
	const uint32_t w = __atomic_load_n(&s_qw, __ATOMIC_RELAXED);
	const uint32_t r = __atomic_load_n(&s_qr, __ATOMIC_ACQUIRE);
	if (w - r >= PG3D_SFX_Q - 1) return;
	s_q[w % PG3D_SFX_Q].clip_id = clip_id;
	s_q[w % PG3D_SFX_Q].vol = volume;
	s_q[w % PG3D_SFX_Q].pan = pan;
	__atomic_store_n(&s_qw, w + 1, __ATOMIC_RELEASE);
}

void pg3d_audio_set_music(int32_t clip_id, float volume)
{
	s_music_vol = pg_clampf(volume, 0.0f, 1.0f);
	__atomic_store_n(&s_music_id, clip_id, __ATOMIC_RELAXED);
}

void pg3d_audio_set_enabled(bool enabled)
{
	__atomic_store_n(&s_enabled, enabled ? 1 : 0, __ATOMIC_RELAXED);
}

bool pg3d_audio_is_enabled(void)
{
	return __atomic_load_n(&s_enabled, __ATOMIC_RELAXED) != 0;
}

uint32_t pg3d_audio_frames_played(void)
{
#ifdef __XSDK__
	XsdkAudioStats st = { 0 };
	xsdk_audio_stats(&st);
	return st.played;
#else
	return 1;
#endif
}

uint32_t pg3d_audio_frames_silent(void)
{
#ifdef __XSDK__
	XsdkAudioStats st = { 0 };
	xsdk_audio_stats(&st);
	return st.silent;
#else
	return 0;
#endif
}
