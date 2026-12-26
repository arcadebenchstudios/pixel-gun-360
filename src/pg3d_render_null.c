#include "src/pg3d_render.h"

bool pg3d_render_init(const Pg3dAssets *assets) { (void)assets; return true; }
void pg3d_render_shutdown(void) {}
bool pg3d_render_upload_level(const Pg3dAssets *assets) { (void)assets; return true; }
bool pg3d_render_frame(const Pg3dGame *g, const PgPadState pads[PG_MAX_LOCAL_PLAYERS], uint32_t fps)
{
	(void)g; (void)pads; (void)fps;
	return true;
}
void pg3d_render_size(uint32_t *w, uint32_t *h) { if (w) *w = 1280; if (h) *h = 720; }
bool pg3d_render_should_quit(void) { return false; }
