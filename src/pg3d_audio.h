#ifndef PG3D_AUDIO_H
#define PG3D_AUDIO_H

#include <stdbool.h>
#include <stdint.h>

#include "src/pg3d_data.h"

bool pg3d_audio_init(const Pg3dAssets *assets);
void pg3d_audio_shutdown(void);
void pg3d_audio_play_sfx(int32_t clip_id, float volume, float pan);
void pg3d_audio_set_music(int32_t clip_id, float volume);
void pg3d_audio_set_enabled(bool enabled);
bool pg3d_audio_is_enabled(void);
uint32_t pg3d_audio_frames_played(void);
uint32_t pg3d_audio_frames_silent(void);

#endif
