/*
 * demo_walk - walk a little character around a top-down meadow, collect
 * gems, with background music.
 *
 * All assets come from bin/walk.pfs, built by tools/pfs_pack from
 * demos/walk/assets/walk.manifest (CMake does this automatically).
 *
 * Shows: asset packs, frame sets with hotspots, sprite animation,
 * y-sorted sprite layer, tiled background layer, translucent effect layer
 * (drifting cloud shadows), UI layer, lighting (ambient + point lights),
 * camera follow/clamp/zoom, collisions, flash + shake, debug text,
 * keyboard + gamepad input, streamed OGG music with volume and position,
 * sound effects (WAV + OGG) and a sound trigger flag driving an effect.
 *
 * Controls: arrows/WASD/d-pad move, X/K/B-button run, Q/E zoom,
 *           N or Start cycles day/dusk/night, Space boom (its sound
 *           trigger flag shakes the screen; it leaves a scorch mark
 *           painted into a decal layer), T stamps the hero
 *           into the decal layer, F flash,
 *           M music on/off, [ ] music volume, R reset gems,
 *           C swinging 3D view (camera look_at), V spin all the way
 *           round (shows sprite backs and the observer), P perspective on/off,
 *           B fade to black and back, F11 or Alt+Enter full screen,
 *           F1 toggle help, Esc quit.
 * Gamepad:  left stick walks (speed follows the tilt), d-pad moves,
 *           B runs, A boom, Y stamp, LB/RB zoom steps, LT/RT zoom
 *           smoothly, Start cycles the time of day.
 * Options:  --auto (character wanders by itself), --tod 0|1|2 (day, dusk,
 *           night), --zoom Z (start zoom), --pack FILE, --no-music,
 *           --tilt (start in the swinging 3D view), --spin (start
 *           spinning round the hero), --persp (start in
 *           perspective), --fullscreen.
 *           Used for automated screenshots.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pfs/pfs.h"

#define WORLD_W 640
#define WORLD_H 400
#define MAX_SOLIDS 128
#define NUM_GEMS 12
#define VIEW_W 320              /* the default virtual screen (pfs_default_config) */
#define FONT_MAIN 0             /* font index of the demo's image font */

/* font.png (made by make_art.py): glyph i of FONT_ORDER sits in cell
 * (i % 16, i / 16) of a 12x11 grid; FONT_ART_W is each glyph's art width,
 * drawn at 2x plus a 1-pixel shadow, so its width in the font is 2w + 2. */
static const char FONT_ORDER[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789!.,:/-?' ";
static const char FONT_ART_W[] = "333333331333543333333353333233333333111133312";

typedef struct {
    pfs_sprite *spr;
    pfs_light *light;
    float base_y, phase;
    int taken;
} gem;

typedef struct {
    /* options */
    int auto_walk, start_tod, no_music, start_tilt, start_spin, start_persp, fullscreen;
    float start_zoom;
    const char *pack_path;
    /* assets (owned by the pack) */
    pfs_pack *pack;
    const pfs_frame *hero[3];      /* walk cycles: down, up, side (4 frames each) */
    const pfs_frame *gem_frames, *tree, *rock;
    pfs_music *theme;
    pfs_sound *chime, *boom;
    /* scene */
    pfs_layer *ground, *decals, *objects, *clouds, *ui;
    pfs_sprite *player, *ui_gems[NUM_GEMS], *panel;
    pfs_sprite *solids[MAX_SOLIDS];
    int solid_count;
    gem gems[NUM_GEMS];
    int gems_taken;
    pfs_light *lantern;
    int facing;        /* 0 down, 1 up, 2 side */
    int time_of_day;   /* 0 day, 1 dusk, 2 night */
    float light_scale; /* point lights matter less in daylight */
    int show_help;
    float target_zoom;
    int tilt;          /* 3D view (look_at demo): 0 off, 1 swing (C), 2 full spin (V) */
    float fade_target; /* B: fade to black and back (1 = shown, 0 = black) */
    float tilt_time;
} demo;

static uint32_t rng_state = 0x1234567u;
static uint32_t rng(void)
{
    rng_state ^= rng_state << 13; rng_state ^= rng_state >> 17; rng_state ^= rng_state << 5;
    return rng_state;
}
static float frand(void) { return (rng() & 0xFFFFFF) / (float)0x1000000; }

/* ------------------------------------------------------------ scene */

static int blocked(demo *d, pfs_rect r)
{
    if (r.x < 0 || r.y < 0 || r.x + r.w > WORLD_W || r.y + r.h > WORLD_H) return 1;
    for (int i = 0; i < d->solid_count; i++) {
        pfs_rect q = pfs_sprite_box(d->solids[i]);
        if (r.x < q.x + q.w && q.x < r.x + r.w && r.y < q.y + q.h && q.y < r.y + r.h) return 1;
    }
    return 0;
}

static void add_solid(demo *d, const pfs_frame *f, float x, float y, int bw, int bh)
{
    if (d->solid_count >= MAX_SOLIDS) return;
    pfs_sprite *s = pfs_sprite_new(d->objects, f, 1);
    s->x = x; s->y = y;
    s->width = bw; s->height = bh;        /* collide with the base only */
    s->hot_x = bw / 2; s->hot_y = bh;
    d->solids[d->solid_count++] = s;
}

static void apply_time_of_day(demo *d)
{
    static const char *names[] = { "day", "dusk", "night" };
    switch (d->time_of_day) {
    case 0: pfs_set_ambient(0xffffff, 1.0f);  d->light_scale = 0.0f; break;
    case 1: pfs_set_ambient(0xb8a0d0, 0.70f); d->light_scale = 0.8f; break;
    case 2: pfs_set_ambient(0x5468b0, 0.35f); d->light_scale = 1.0f; break;
    }
    fprintf(stderr, "demo: time of day -> %s\n", names[d->time_of_day]);
}

static void reset_gems(demo *d)
{
    d->gems_taken = 0;
    for (int i = 0; i < NUM_GEMS; i++) {
        gem *g = &d->gems[i];
        g->taken = 0;
        g->spr->visible = 1;
        g->light->enabled = 1;
        d->ui_gems[i]->alpha = 0.35f;
        d->ui_gems[i]->tint = 0x606060;
    }
}

static int load_assets(demo *d)
{
    char path[1024];
    if (d->pack_path) snprintf(path, sizeof path, "%s", d->pack_path);
    else snprintf(path, sizeof path, "%swalk.pfs", pfs_base_path());   /* next to the exe */
    d->pack = pfs_pack_load(path);
    if (!d->pack) return -1;

    int n;
    d->hero[0] = pfs_pack_frames(d->pack, "hero_down", &n);
    d->hero[1] = pfs_pack_frames(d->pack, "hero_up", &n);
    d->hero[2] = pfs_pack_frames(d->pack, "hero_side", &n);
    d->gem_frames = pfs_pack_frames(d->pack, "gem", &n);
    d->tree = pfs_pack_frames(d->pack, "tree", &n);
    d->rock = pfs_pack_frames(d->pack, "rock", &n);
    d->theme = pfs_pack_music(d->pack, "theme");
    d->chime = pfs_pack_sound_at(d->pack, 0);    /* sounds by number ...  */
    d->boom = pfs_pack_sound(d->pack, "boom");   /* ... or by name        */
    /* Trigger flag: the boom's attack goes over 0.7 -> shake + flash. */
    pfs_sound_set_trigger(d->boom, 0.7f);
    /* The observer: hotspot at the bottom centre of its face. It sits behind
     * the camera, so it's only seen when the camera spins round (V). */
    pfs_observer_set(pfs_pack_image(d->pack, "observer"), 20, 39);
    if (!d->hero[0] || !d->hero[1] || !d->hero[2] || !d->gem_frames || !d->tree || !d->rock)
        return -1;
    return 0;
}

static int demo_init(void *user)
{
    demo *d = user;
    if (load_assets(d) != 0) return -1;

    /* Layers. z orders within a group; groups are drawn world -> effect -> UI. */
    d->ground = pfs_layer_background(0, pfs_pack_image(d->pack, "ground"), PFS_REPEAT_X | PFS_REPEAT_Y);
    /* Scorch marks: a transparent world-sized image on the same plane,
     * drawn just after the ground (same z keeps creation order). Painting
     * the ground itself would repeat the mark on every copy of its tile. */
    {
        uint8_t *clear = calloc((size_t)WORLD_W * WORLD_H, 4);
        d->decals = pfs_layer_background(0, pfs_image_create(WORLD_W, WORLD_H, clear, 0), 0);
        free(clear);
    }
    d->objects = pfs_layer_sprites(1, PFS_SORT_Y);
    d->clouds = pfs_layer_effect(0, pfs_pack_image(d->pack, "clouds"), PFS_REPEAT_X | PFS_REPEAT_Y);
    d->clouds->scroll_x = d->clouds->scroll_y = 1.15f;   /* a touch of parallax */
    d->ui = pfs_layer_ui(0);

    /* Border of trees, then scattered trees and rocks. */
    for (int x = 8; x < WORLD_W; x += 20) {
        add_solid(d, d->tree, x, 18, 6, 4);
        add_solid(d, d->tree, x + 10, WORLD_H - 2, 6, 4);
    }
    for (int y = 40; y < WORLD_H - 10; y += 22) {
        add_solid(d, d->tree, 8, y, 6, 4);
        add_solid(d, d->tree, WORLD_W - 8, y + 11, 6, 4);
    }
    const float cx = WORLD_W / 2.0f, cy = WORLD_H / 2.0f;
    for (int i = 0; i < 22 && d->solid_count < MAX_SOLIDS; i++) {
        float x = 40 + frand() * (WORLD_W - 80), y = 50 + frand() * (WORLD_H - 90);
        if (fabsf(x - cx) < 40 && fabsf(y - cy) < 30) continue;   /* keep spawn clear */
        if (i % 3 == 0) add_solid(d, d->rock, x, y, 10, 5);
        else add_solid(d, d->tree, x, y, 6, 4);
    }

    /* Gems: placed where they don't overlap anything solid. */
    for (int i = 0; i < NUM_GEMS; i++) {
        gem *g = &d->gems[i];
        g->spr = pfs_sprite_new(d->objects, d->gem_frames, 2);
        pfs_sprite_play(g->spr, 0, 2, 3 + frand() * 2);
        for (int tries = 0; tries < 200; tries++) {
            g->spr->x = 30 + frand() * (WORLD_W - 60);
            g->spr->y = 40 + frand() * (WORLD_H - 70);
            pfs_rect r = pfs_sprite_box(g->spr);
            r.x -= 6; r.y -= 6; r.w += 12; r.h += 12;
            if (!blocked(d, r)) break;
        }
        g->base_y = g->spr->y;
        g->phase = frand() * 6.28f;
        g->light = pfs_light_add(g->spr->x, g->spr->y - 4, 0x60e0ff, 0.9f, 36);
        /* UI counter icon */
        pfs_sprite *u = pfs_sprite_new(d->ui, d->gem_frames, 1);
        u->x = 8 + i * 10; u->y = 12;
        d->ui_gems[i] = u;
    }

    /* Image font: one table entry per character, cut from font.png. */
    {
        pfs_image *fimg = pfs_pack_image(d->pack, "font");
        pfs_glyph glyphs[sizeof FONT_ORDER];
        int n = 0;
        for (int i = 0; FONT_ORDER[i]; i++)
            glyphs[n++] = (pfs_glyph){ FONT_ORDER[i], fimg, (i % 16) * 12, (i / 16) * 11,
                                       2 * (FONT_ART_W[i] - '0') + 2 };
        pfs_font_define(FONT_MAIN, 11, glyphs, n);
    }
    /* A UI image (top-left placement) behind the gem count, top right. */
    d->panel = pfs_ui_image(d->ui, pfs_pack_image(d->pack, "panel"), VIEW_W - 88, 4);

    /* Player: collision box is the feet (10x5), hotspot bottom-centre. */
    d->player = pfs_sprite_new(d->objects, d->hero[0], 4);
    d->player->x = cx; d->player->y = cy;
    d->player->width = 10; d->player->height = 5;
    d->player->hot_x = 5; d->player->hot_y = 5;
    d->lantern = pfs_light_add(cx, cy, 0xffc070, 1.1f, 96);

    pfs_camera *cam = pfs_camera_get();
    cam->x = cx; cam->y = cy;
    cam->bounds_x = 0; cam->bounds_y = 0; cam->bounds_w = WORLD_W; cam->bounds_h = WORLD_H;
    d->target_zoom = d->start_zoom >= 1.0f ? d->start_zoom : 1.0f;
    d->fade_target = 1.0f;
    cam->zoom = d->target_zoom;

    d->time_of_day = d->start_tod;
    apply_time_of_day(d);
    reset_gems(d);
    d->show_help = 1;

    pfs_music_set_volume(0.7f);
    if (d->theme && !d->no_music) pfs_music_play(d->theme, 1);
    return 0;
}

/* --------------------------------------------------------------- update */

static void demo_update(void *user, float dt)
{
    demo *d = user;
    pfs_sprite *p = d->player;
    double t = pfs_time();

    if (pfs_key_pressed(PFS_KEY_ESCAPE)) pfs_quit();
    if (pfs_key_pressed(PFS_KEY_F1)) d->show_help = !d->show_help;
    if (pfs_key_pressed(PFS_KEY_F11) ||
        (pfs_key_pressed(PFS_KEY_RETURN) && (pfs_key_down(PFS_KEY_LALT) || pfs_key_down(PFS_KEY_RALT))))
        pfs_toggle_fullscreen();
    if (pfs_key_pressed(PFS_KEY_N) || pfs_button_pressed(PFS_BTN_START)) {
        d->time_of_day = (d->time_of_day + 1) % 3;
        apply_time_of_day(d);
    }
    /* Space plays the boom; the screen shake comes from its trigger flag,
     * i.e. when the sample actually gets loud, not when the key is hit. */
    /* It also scorches the ground under the hero: painted into the decal
     * layer's image, so the mark stays for the rest of the run. */
    if (pfs_key_pressed(PFS_KEY_SPACE) || pfs_button_pressed(PFS_BTN_A)) {
        pfs_sound_play(d->boom, 0);
        pfs_layer_paint_circle(d->decals, p->x, p->y, 11, 0x1a1c2c50);
        pfs_layer_paint_circle(d->decals, p->x, p->y, 7, 0x1a1c2c70);
        pfs_layer_paint_circle(d->decals, p->x, p->y, 3, 0x3b2a2090);
    }
    /* T stamps a faded copy of the hero (current frame and facing) into
     * the decal layer, where it stays. */
    if (pfs_key_pressed(PFS_KEY_T) || pfs_button_pressed(PFS_BTN_Y)) {
        float a = p->alpha;
        p->alpha = 0.45f;
        pfs_layer_paint_sprite(d->decals, p);
        p->alpha = a;
    }
    if (pfs_sound_triggered(d->boom)) {
        pfs_fx_shake(4, 0.4f);
        pfs_fx_flash(0xffd0a0, 0.35f, 0.15f);
    }
    if (pfs_key_pressed(PFS_KEY_F)) pfs_fx_flash(0xffffff, 0.8f, 0.3f);
    if (pfs_key_pressed(PFS_KEY_R)) reset_gems(d);
    if (pfs_key_pressed(PFS_KEY_E) || pfs_key_pressed(PFS_KEY_EQUALS) || pfs_button_pressed(PFS_BTN_R))
        d->target_zoom *= 1.5f;
    if (pfs_key_pressed(PFS_KEY_Q) || pfs_key_pressed(PFS_KEY_MINUS) || pfs_button_pressed(PFS_BTN_L))
        d->target_zoom /= 1.5f;
    /* gamepad triggers zoom smoothly: RT in, LT out, faster the harder */
    d->target_zoom *= 1.0f + (pfs_pad_axis(PFS_AXIS_R2) - pfs_pad_axis(PFS_AXIS_L2)) * 1.5f * dt;
    if (d->target_zoom < 1.0f) d->target_zoom = 1.0f;
    if (d->target_zoom > 3.375f) d->target_zoom = 3.375f;

    /* --- music controls */
    int first = pfs_frame_count() < 2 && !d->tilt;   /* start options, once */
    int want = pfs_key_pressed(PFS_KEY_C) || (first && d->start_tilt) ? 1
             : pfs_key_pressed(PFS_KEY_V) || (first && d->start_spin) ? 2 : 0;
    if (want) {
        pfs_camera *c = pfs_camera_get();
        d->tilt = d->tilt == want ? 0 : want;     /* same key again: back to normal */
        d->tilt_time = 0;
        if (d->tilt) {
            c->bounds_w = 0;              /* bounds are for 2D scrolling */
        } else {
            pfs_camera_reset_view();      /* straight-on again */
            c->bounds_w = WORLD_W;
        }
    }
    if (pfs_key_pressed(PFS_KEY_P) || (d->start_persp && pfs_frame_count() < 2 &&
                                       pfs_camera_get()->projection != PFS_PERSPECTIVE))
        pfs_camera_toggle_projection();
    /* --- B: full-screen fade (scene and UI brightness together, 0.6 s) */
    if (pfs_key_pressed(PFS_KEY_B)) d->fade_target = d->fade_target > 0.5f ? 0.0f : 1.0f;
    {
        float b = pfs_scene_brightness(), step = dt / 0.6f;
        b = b < d->fade_target ? fminf(b + step, d->fade_target) : fmaxf(b - step, d->fade_target);
        pfs_set_brightness(b);
    }
    if (pfs_key_pressed(PFS_KEY_M)) {
        if (pfs_music_playing()) pfs_music_stop();
        else pfs_music_play(d->theme, 1);
    }
    if (pfs_key_pressed(PFS_KEY_RIGHTBRACKET)) pfs_music_set_volume(fminf(1.0f, pfs_music_volume() + 0.1f));
    if (pfs_key_pressed(PFS_KEY_LEFTBRACKET))  pfs_music_set_volume(fmaxf(0.0f, pfs_music_volume() - 0.1f));

    /* --- input -> movement */
    float mx = 0, my = 0, tilt = 1;
    if (d->auto_walk) {                 /* lazy figure-of-eight wander */
        mx = cosf((float)t * 0.7f);
        my = sinf((float)t * 1.4f);
    } else if (pfs_pad_axis(PFS_AXIS_LEFT_X) != 0 || pfs_pad_axis(PFS_AXIS_LEFT_Y) != 0) {
        /* analog stick: direction and speed from how far it's pushed */
        mx = pfs_pad_axis(PFS_AXIS_LEFT_X);
        my = pfs_pad_axis(PFS_AXIS_LEFT_Y);
        tilt = sqrtf(mx * mx + my * my);
    } else {
        mx = (float)(pfs_button_down(PFS_BTN_RIGHT) - pfs_button_down(PFS_BTN_LEFT));
        my = (float)(pfs_button_down(PFS_BTN_DOWN) - pfs_button_down(PFS_BTN_UP));
    }
    float len = sqrtf(mx * mx + my * my);
    float speed = (pfs_button_down(PFS_BTN_B) ? 120.0f : 70.0f) * (tilt > 1 ? 1 : tilt);
    if (len > 0.1f) {
        mx /= len; my /= len;
        /* move one axis at a time so we slide along obstacles */
        float ox = p->x;
        p->x += mx * speed * dt;
        if (blocked(d, pfs_sprite_box(p))) p->x = ox;
        float oy = p->y;
        p->y += my * speed * dt;
        if (blocked(d, pfs_sprite_box(p))) p->y = oy;

        if (fabsf(mx) > fabsf(my)) { d->facing = 2; p->flip_x = mx < 0; }
        else { d->facing = my < 0 ? 1 : 0; p->flip_x = 0; }
        p->frames = d->hero[d->facing];         /* swap walk cycle */
        pfs_sprite_play(p, 0, 4, speed > 100 ? 12.0f : speed > 40 ? 8.0f : 5.0f);
    } else {
        p->frames = d->hero[d->facing];
        pfs_sprite_play(p, 0, 1, 0);             /* stand still */
    }

    /* --- gems: bob, collide, collect */
    for (int i = 0; i < NUM_GEMS; i++) {
        gem *g = &d->gems[i];
        if (g->taken) continue;
        g->spr->y = g->base_y + roundf(sinf((float)t * 3 + g->phase) * 1.5f);
        g->light->intensity = (0.7f + 0.25f * sinf((float)t * 4 + g->phase)) * d->light_scale;
        if (pfs_sprite_overlap(p, g->spr)) {
            g->taken = 1;
            g->spr->visible = 0;
            g->light->enabled = 0;
            d->ui_gems[d->gems_taken]->alpha = 1.0f;
            d->ui_gems[d->gems_taken]->tint = 0xffffff;
            d->gems_taken++;
            pfs_sound_play(d->chime, 0);
            if (d->gems_taken == NUM_GEMS) {
                pfs_fx_flash(0xffe080, 0.9f, 0.8f);
                pfs_fx_shake(5, 0.6f);
            } else {
                pfs_fx_flash(0x80f0ff, 0.35f, 0.15f);
            }
        }
    }

    /* --- lantern follows the player and flickers with the music's level */
    d->lantern->x = p->x;
    d->lantern->y = p->y - 8;
    d->lantern->intensity = (1.0f + 0.3f * pfs_music_level()) * d->light_scale;

    /* --- camera follow (smoothed) and zoom */
    pfs_camera *cam = pfs_camera_get();
    cam->zoom += (d->target_zoom - cam->zoom) * 0.15f;
    if (d->tilt) {
        /* Swing the camera's position side to side on an arc above the
         * hero, below and in front of them, and keep looking at them. */
        d->tilt_time += dt;
        /* C: swing +-40 degrees.  V: go all the way round (about 5 s per
         * turn); past 90 degrees the camera sees the sprites' backs, and the
         * observer easter egg, floating behind the camera, comes into view. */
        float a = d->tilt == 2 ? d->tilt_time * 1.2f : 0.7f * sinf(d->tilt_time * 0.8f);
        cam->x = p->x + 800.0f * sinf(a);
        cam->y = p->y + (d->tilt == 2 ? 300.0f : 700.0f);
        cam->z = 800.0f * cosf(a) + d->objects->z * PFS_LAYER_DEPTH;
        pfs_camera_look_at(p->x, p->y - 8, d->objects->z * PFS_LAYER_DEPTH);
    } else {
        cam->x += (p->x - cam->x) * 0.12f;
        cam->y += (p->y - 8 - cam->y) * 0.12f;
    }

    /* --- the observer hovers over the hero (only visible from behind) */
    pfs_observer *obs = pfs_observer_get();
    obs->x = p->x;
    obs->y = p->y - 24;

    /* --- clouds drift */
    d->clouds->offset_x += 6.0f * dt;
    d->clouds->offset_y += 2.0f * dt;

    /* --- image-font text on the UI layer (written every frame) */
    {
        char buf[32];
        snprintf(buf, sizeof buf, "GEMS %d/%d", d->gems_taken, NUM_GEMS);
        int w = pfs_font_width(FONT_MAIN, buf);      /* centre it in the panel */
        pfs_font_write(d->ui, FONT_MAIN, d->panel->x + (pfs_image_width(d->panel->frames->image) - w) / 2,
                       d->panel->y + 3, buf);
        if (d->gems_taken == NUM_GEMS) {
            const char *msg = "ALL GEMS FOUND!\nPRESS R TO PLAY AGAIN";
            int mw = pfs_font_width(FONT_MAIN, msg);
            pfs_font_write(NULL, FONT_MAIN, (VIEW_W - mw) / 2, 96, msg);
        }
    }

    /* --- debug overlay (window pixels) */
    pfs_debug_text(8, 8 + 16 * 4, 0xffffff, 0, "FPS %.0f  gems %d/%d  zoom %.2f  %s  pad: %s",
                   pfs_fps(), d->gems_taken, NUM_GEMS, cam->zoom,
                   cam->projection == PFS_PERSPECTIVE ? "perspective" : "orthographic",
                   pfs_pad_connected() ? pfs_pad_name() : "none");
    if (pfs_music_playing()) {
        double pos = pfs_music_position();
        int bars = (int)(pfs_music_level() * 20 + 0.5f);
        pfs_debug_text(8, 8 + 16 * 5, 0xa0e0ff, 0,
                       "music %d:%04.1f / %d:%04.1f  sample %llu @ %d Hz  vol %3.0f%%  [%-20.*s]",
                       (int)pos / 60, fmod(pos, 60.0), (int)pfs_music_length(NULL) / 60,
                       fmod(pfs_music_length(NULL), 60.0),
                       (unsigned long long)pfs_music_position_samples(), pfs_music_sample_rate(NULL),
                       pfs_music_volume() * 100, bars, "||||||||||||||||||||");
    } else {
        pfs_debug_text(8, 8 + 16 * 5, 0xa0e0ff, 0, "music stopped (M to play)");
    }
    if (d->show_help) {
        int ww, wh;
        pfs_window_size(&ww, &wh);
        pfs_debug_text(8, wh - 8 - 16 * 4, 0xd0d0d0, 0,
                       "move: arrows/WASD  run: X  zoom: Q/E  light: N  boom: Space  stamp: T  flash: F\n"
                       "music: M  volume: [ ]  3D view: C  spin: V  perspective: P  fade: B  reset: R\n"
                       "full screen: F11 or Alt+Enter  help: F1  quit: Esc\n"
                       "pad: stick walk  B run  A boom  Y stamp  LB/RB LT/RT zoom  Start light");
    }
}

int main(int argc, char **argv)
{
    static demo d;
    d.start_tod = 1;   /* dusk: lights visible, scene still readable */
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--auto")) d.auto_walk = 1;
        else if (!strcmp(argv[i], "--no-music")) d.no_music = 1;
        else if (!strcmp(argv[i], "--tilt")) d.start_tilt = 1;
        else if (!strcmp(argv[i], "--spin")) d.start_spin = 1;
        else if (!strcmp(argv[i], "--persp")) d.start_persp = 1;
        else if (!strcmp(argv[i], "--fullscreen")) d.fullscreen = 1;
        else if (!strcmp(argv[i], "--tod") && i + 1 < argc) d.start_tod = atoi(argv[++i]) % 3;
        else if (!strcmp(argv[i], "--zoom") && i + 1 < argc) d.start_zoom = (float)atof(argv[++i]);
        else if (!strcmp(argv[i], "--pack") && i + 1 < argc) d.pack_path = argv[++i];
    }

    pfs_config cfg = pfs_default_config();
    cfg.title = "pfs_gl - walk demo";
    cfg.clear_color = 0x1a1c2c;
    cfg.fullscreen = d.fullscreen;

    pfs_callbacks cb = { demo_init, demo_update, NULL };
    return pfs_run(&cfg, &cb, &d);
}
