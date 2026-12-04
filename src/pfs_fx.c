/* pfs_fx.c - whole-screen effects. Flash and shake are applied in the
 * present pass, after the scene and UI have been composed; brightness is
 * applied per pass in the shader (scene passes vs the UI pass). */
#include <stdlib.h>
#include "pfs_internal.h"

void pfs_fx_flash(uint32_t color, float strength, float seconds)
{
    pfs_rgb(color, G.flash_rgb);
    G.flash_strength = strength;
    G.flash_dur = seconds > 0 ? seconds : 0.001f;
    G.flash_time = G.flash_dur;
}

void pfs_fx_shake(float pixels, float seconds)
{
    G.shake_px = pixels;
    G.shake_dur = seconds > 0 ? seconds : 0.001f;
    G.shake_time = G.shake_dur;
}

void  pfs_set_scene_brightness(float level) { G.bright_scene = level > 0 ? level : 0; }
void  pfs_set_ui_brightness(float level)    { G.bright_ui = level > 0 ? level : 0; }
void  pfs_set_brightness(float level)       { pfs_set_scene_brightness(level); pfs_set_ui_brightness(level); }
float pfs_scene_brightness(void)            { return G.bright_scene; }
float pfs_ui_brightness(void)               { return G.bright_ui; }

void fx_tick(float dt)
{
    if (G.flash_time > 0) G.flash_time -= dt;
    if (G.flash_time < 0) G.flash_time = 0;

    if (G.shake_time > 0) {
        G.shake_time -= dt;
        float k = G.shake_time > 0 ? G.shake_time / G.shake_dur : 0;   /* decays */
        float m = G.shake_px * k;
        G.shake_x = ((rand() / (float)RAND_MAX) * 2 - 1) * m;
        G.shake_y = ((rand() / (float)RAND_MAX) * 2 - 1) * m;
    } else {
        G.shake_time = 0;
        G.shake_x = G.shake_y = 0;
    }
}
