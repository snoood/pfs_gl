/*
 * pfs_core.c - engine lifecycle and the main loop.
 *
 *   pfs_run():  init platform -> init renderer -> init audio -> init scene
 *               -> game init()  (asset loading / scene building)
 *               -> main loop    (see below)
 *               -> game shutdown() -> free scene, packs, music, images
 *               -> close audio + window
 *
 *   main loop, once per frame:
 *     1. poll window events, keyboard and gamepad
 *     2. game update(dt)          - logic, collisions, triggers
 *     3. engine tick              - sprite animation, effect timers, camera
 *     4. render frame + swap
 *     5. sleep until the next frame is due (consistent FPS)
 *
 * Testing hooks (environment variables):
 *   PFS_MAX_FRAMES=N        quit after N frames
 *   PFS_SCREENSHOT=out.ppm  save the last frame (with PFS_MAX_FRAMES)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pfs_internal.h"

pfs_engine G;

pfs_config pfs_default_config(void)
{
    pfs_config c;
    c.title = "pfs_gl";
    c.virtual_width = 320;
    c.virtual_height = 240;
    c.window_scale = 3;
    c.target_fps = 60;
    c.vsync = 1;
    c.clear_color = 0x000000;
    c.fullscreen = 0;
    return c;
}

void pfs_quit(void) { G.running = 0; }
double pfs_time(void) { return plat_time() - G.start_time; }
uint64_t pfs_frame_count(void) { return G.frames; }
float pfs_fps(void) { return G.fps; }
void pfs_window_size(int *w, int *h) { plat_drawable_size(w, h); }
int  pfs_set_fullscreen(int on)  { return plat_set_fullscreen(on); }
int  pfs_fullscreen(void)        { return plat_fullscreen(); }
int  pfs_toggle_fullscreen(void) { plat_set_fullscreen(!plat_fullscreen()); return plat_fullscreen(); }
const char *pfs_base_path(void) { return plat_base_path(); }

int pfs_button_down(pfs_button b)    { return (unsigned)b < PFS_BTN_COUNT && G.btn[b]; }
int pfs_button_pressed(pfs_button b) { return (unsigned)b < PFS_BTN_COUNT && G.btn[b] && !G.btn_prev[b]; }
float pfs_pad_axis(pfs_axis a)       { return (unsigned)a < PFS_AXIS_COUNT ? G.axes[a] : 0.0f; }
void  pfs_pad_set_deadzone(float dz) { G.pad_deadzone = dz < 0 ? 0 : dz > 0.9f ? 0.9f : dz; }
float pfs_pad_deadzone(void)         { return G.pad_deadzone; }
int   pfs_pad_connected(void)        { return plat_pad_name() != NULL; }
const char *pfs_pad_name(void)       { const char *n = plat_pad_name(); return n ? n : ""; }
int pfs_key_down(int k)    { return k >= 0 && k < PFS_KEY_COUNT && G.keys[k]; }
int pfs_key_pressed(int k) { return k >= 0 && k < PFS_KEY_COUNT && G.keys[k] && !G.keys_prev[k]; }

void pfs_screenshot(const char *path)
{
    snprintf(G.screenshot_path, sizeof G.screenshot_path, "%s", path ? path : "");
}

int pfs_run(const pfs_config *cfg_in, const pfs_callbacks *cb, void *user)
{
    memset(&G, 0, sizeof G);
    G.cfg = cfg_in ? *cfg_in : pfs_default_config();
    if (G.cfg.virtual_width <= 0)  G.cfg.virtual_width = 320;
    if (G.cfg.virtual_height <= 0) G.cfg.virtual_height = 240;
    if (G.cfg.window_scale <= 0)   G.cfg.window_scale = 1;
    if (G.cfg.target_fps <= 0)     G.cfg.target_fps = 60;
    if (!G.cfg.title)              G.cfg.title = "pfs_gl";

    long max_frames = 0;
    const char *env = getenv("PFS_MAX_FRAMES");
    if (env) max_frames = strtol(env, NULL, 10);
    const char *shot = getenv("PFS_SCREENSHOT");

    int rc = 0;
    if (plat_init(&G.cfg) != 0 || render_init() != 0) {
        rc = 1;
        goto done;
    }
    audio_init();
    scene_init();

    if (cb && cb->init && cb->init(user) != 0) {
        fprintf(stderr, "pfs: game init failed\n");
        rc = 2;
        goto done_game;
    }

    const double dt = 1.0 / G.cfg.target_fps;
    G.start_time = plat_time();
    double next = G.start_time;
    double fps_t0 = G.start_time;
    int fps_frames = 0;
    G.running = 1;

    while (G.running) {
        plat_poll();                               /* 1. input   */
        if (!G.running) break;
        audio_tick();                              /*    sound trigger flags */
        if (cb && cb->update) cb->update(user, (float)dt);  /* 2. logic */
        scene_tick((float)dt);                     /* 3. engine  */
        fx_tick((float)dt);

        if (max_frames && (long)G.frames + 1 >= max_frames) {
            if (shot) pfs_screenshot(shot);
            G.running = 0;
        }
        render_frame();                            /* 4. render  */
        text_reset();
        font_reset();
        G.frames++;

        fps_frames++;                              /* 5. pacing  */
        double now = plat_time();
        if (now - fps_t0 >= 0.5) {
            G.fps = (float)(fps_frames / (now - fps_t0));
            fps_frames = 0;
            fps_t0 = now;
        }
        next += dt;
        if (now < next) plat_sleep(next - now);
        else if (now - next > 0.25) next = now;    /* fell behind: resync */
    }

done_game:
    if (cb && cb->shutdown) cb->shutdown(user);
    scene_shutdown();
    packs_free_all();
    audio_shutdown();
done:
    images_free_all();
    render_shutdown();
    plat_shutdown();
    free(G.text_cmds);
    free(G.text_chars);
    font_shutdown();
    return rc;
}
