/* pfs_fx.c - whole-screen effects (flash, shake). Applied in the present
 * pass, after the scene and UI have been composed. */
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
