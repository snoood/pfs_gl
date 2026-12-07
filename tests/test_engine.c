/*
 * test_engine - automated checks for music playback and asset packs.
 * Run via ctest (uses SDL's offscreen video + disk audio drivers so it
 * needs no display or speakers):   ctest --test-dir build
 *
 *   test_engine <pack.pfs>
 *
 * Built with PFS_TEST_EMBEDDED (test_engine_embedded), the same checks run
 * on the walk pack compiled into the executable (pfs_pack_load_memory).
 *
 * Music is tested with a tiny synthetic WAV (0.25 s, 22050 Hz, mono) built
 * in memory, so the test also covers WAV loading and resampling.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pfs/pfs.h"
#ifdef PFS_TEST_EMBEDDED
#include "walk_pack.h"
#endif

static int failures;
#define CHECK(cond, ...) do { if (!(cond)) { failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); \
    printf(__VA_ARGS__); printf("\n"); } else { printf("ok   "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static const char *pack_path;
static pfs_music *tone;
static unsigned char wav[44 + 22050 / 4 * 2];

static void put32(unsigned char *p, unsigned v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }

/* Sound-effect test samples: 0.1 s, 22050 Hz, mono 16-bit, a quiet
 * square wave (+-1000) with one spike of the given value at frame 1000. */
#define SFX_FRAMES 2205
static unsigned char sfx_wav[5][44 + SFX_FRAMES * 2];
static pfs_sound *sfx[5];

static void make_spike_wav(unsigned char *w, int spike)
{
    const unsigned rate = 22050, bytes = SFX_FRAMES * 2;
    memcpy(w, "RIFF", 4); put32(w + 4, 36 + bytes); memcpy(w + 8, "WAVEfmt ", 8);
    put32(w + 16, 16); w[20] = 1; w[21] = 0; w[22] = 1; w[23] = 0;
    put32(w + 24, rate); put32(w + 28, rate * 2); w[32] = 2; w[33] = 0; w[34] = 16; w[35] = 0;
    memcpy(w + 36, "data", 4); put32(w + 40, bytes);
    for (int i = 0; i < SFX_FRAMES; i++) {
        int v = i == 1000 ? spike : ((i / 20) & 1 ? 1000 : -1000);
        w[44 + i * 2] = v & 0xFF; w[45 + i * 2] = (v >> 8) & 0xFF;
    }
}

static void make_wav(void)
{
    const unsigned rate = 22050, frames = rate / 4, bytes = frames * 2;
    memcpy(wav, "RIFF", 4); put32(wav + 4, 36 + bytes); memcpy(wav + 8, "WAVEfmt ", 8);
    put32(wav + 16, 16); wav[20] = 1; wav[21] = 0; wav[22] = 1; wav[23] = 0;  /* PCM mono */
    put32(wav + 24, rate); put32(wav + 28, rate * 2); wav[32] = 2; wav[33] = 0; wav[34] = 16; wav[35] = 0;
    memcpy(wav + 36, "data", 4); put32(wav + 40, bytes);
    for (unsigned i = 0; i < frames; i++) {   /* 440 Hz at half amplitude */
        short s = (short)(16384 * sin(2 * 3.14159265358979 * 440 * i / rate));
        wav[44 + i * 2] = s & 0xFF; wav[45 + i * 2] = (s >> 8) & 0xFF;
    }
}

/* 1 s, 22050 Hz mono: first half silent, second half a +-16384 square
 * wave (level 0.5), so a seek can be checked by what it sounds like. */
static unsigned char halves_wav[44 + 22050 * 2];
static pfs_music *halves;
static pfs_pack *seek_pack;
static double seek_cost;

static void make_halves_wav(void)
{
    unsigned char *w = halves_wav;
    const unsigned rate = 22050, bytes = rate * 2;
    memcpy(w, "RIFF", 4); put32(w + 4, 36 + bytes); memcpy(w + 8, "WAVEfmt ", 8);
    put32(w + 16, 16); w[20] = 1; w[21] = 0; w[22] = 1; w[23] = 0;
    put32(w + 24, rate); put32(w + 28, rate * 2); w[32] = 2; w[33] = 0; w[34] = 16; w[35] = 0;
    memcpy(w + 36, "data", 4); put32(w + 40, bytes);
    for (unsigned i = 0; i < rate; i++) {
        int v = i < rate / 2 ? 0 : ((i / 25) & 1 ? 16384 : -16384);
        w[44 + i * 2] = v & 0xFF; w[45 + i * 2] = (v >> 8) & 0xFF;
    }
}

static pfs_pack *open_test_pack(void)
{
#ifdef PFS_TEST_EMBEDDED
    return pfs_pack_load_memory(walk_pack, walk_pack_size);
#else
    return pfs_pack_load(pack_path);
#endif
}

static int init(void *u)
{
    /* ---- pack */
#ifdef PFS_TEST_EMBEDDED
    pfs_pack *p = open_test_pack();
    CHECK(p != NULL, "embedded pack loads from memory (%zu bytes)", walk_pack_size);
    CHECK(pfs_pack_load_memory(walk_pack, 10) == NULL, "truncated memory pack fails cleanly");
    CHECK(pfs_pack_load_memory(NULL, 0) == NULL, "NULL memory pack fails cleanly");
#else
    pfs_pack *p = open_test_pack();
    CHECK(p != NULL, "pack loads (%s)", pack_path);
#endif
    if (p) {
        int n = 0;
        const pfs_frame *f = pfs_pack_frames(p, "hero_down", &n);
        CHECK(f && n == 4, "frame set hero_down has 4 frames (got %d)", n);
        CHECK(f && f[1].x == 16 && f[1].y == 0 && f[1].w == 16 && f[1].hot_y == 15,
              "grid frame 1 is cell (1,0) with hotspot y 15");
        f = pfs_pack_frames(p, "tree", &n);
        CHECK(f && n == 1 && f[0].w == 16 && f[0].h == 19, "tree frame is 16x19");
        pfs_image *img = pfs_pack_image(p, "ground");
        CHECK(img && pfs_image_width(img) == 96, "ground image is 96 wide");
        CHECK(f && f[0].image == pfs_pack_image(p, "sheet"), "frames point at their image");
        pfs_music *m = pfs_pack_music(p, "theme");
        CHECK(m && pfs_music_sample_rate(m) == 44100, "theme music is 44100 Hz");
        CHECK(m && fabs(pfs_music_length(m) - 756000 / 44100.0) < 0.01, "theme is 17.14 s (%.3f)",
              m ? pfs_music_length(m) : 0);
        pfs_sound *chime = pfs_pack_sound(p, "chime"), *boom = pfs_pack_sound(p, "boom");
        CHECK(chime && pfs_sound_sample_rate(chime) == 22050 && pfs_sound_channels(chime) == 1,
              "chime sound (WAV) decoded from the pack");
        CHECK(boom && pfs_sound_sample_rate(boom) == 44100 && fabs(pfs_sound_length(boom) - 1.1) < 0.01,
              "boom sound (OGG) decoded from the pack (%.3f s)", boom ? pfs_sound_length(boom) : 0);
        CHECK(pfs_pack_sound_count(p) == 2 && pfs_pack_sound_at(p, 0) == chime && pfs_pack_sound_at(p, 1) == boom,
              "sounds are numbered in manifest order");
        CHECK(pfs_pack_sound_at(p, 2) == NULL && pfs_pack_sound_at(p, -1) == NULL, "sound number out of range is NULL");
        CHECK(pfs_pack_image(p, "nope") == NULL, "missing name returns NULL");
        pfs_pack_free(p);
    }
    CHECK(pfs_pack_load("does-not-exist.pfs") == NULL, "missing pack file fails cleanly");

    /* ---- camera helpers (virtual screen 320x240, camera starts centred) */
    {
        pfs_camera *c = pfs_camera_get();
        float sx, sy;
        CHECK(c->z == PFS_CAMERA_Z && c->pitch == 0 && c->yaw == 0 && c->roll == 0,
              "camera starts straight-on at z %.0f", PFS_CAMERA_Z);
        pfs_camera_project(170, 100, 0, &sx, &sy);
        CHECK(fabsf(sx - 170) < 1e-3f && fabsf(sy - 100) < 1e-3f, "straight-on projection is 1:1 (%.2f, %.2f)", sx, sy);
        pfs_camera_project(170, 100, -48, &sx, &sy);
        CHECK(fabsf(sx - 170) < 1e-3f && fabsf(sy - 100) < 1e-3f, "straight-on: depth doesn't move points");

        CHECK(pfs_camera_look_at(220, 80, 0) == 0, "look_at succeeds");
        pfs_camera_project(220, 80, 0, &sx, &sy);
        CHECK(fabsf(sx - 160) < 0.01f && fabsf(sy - 120) < 0.01f, "look_at target is at screen centre (%.3f, %.3f)", sx, sy);
        CHECK(c->yaw > 0 && c->pitch > 0, "target right and up gives yaw > 0, pitch > 0");

        c->x = 400; c->y = 300; c->z = 300; c->roll = 0.5f; c->zoom = 2;
        pfs_camera_look_at(100, 50, 2 * PFS_LAYER_DEPTH);
        pfs_camera_project(100, 50, 2 * PFS_LAYER_DEPTH, &sx, &sy);
        CHECK(fabsf(sx - 160) < 0.01f && fabsf(sy - 120) < 0.01f,
              "look_at from a moved, rolled, zoomed camera centres the target (%.3f, %.3f)", sx, sy);
        CHECK(c->roll == 0.5f && c->x == 400 && c->zoom == 2, "look_at leaves position, roll and zoom alone");
        CHECK(pfs_camera_look_at(400, 300, 300) == -1, "look_at own position fails");

        pfs_camera_reset_view();
        CHECK(c->pitch == 0 && c->yaw == 0 && c->roll == 0 && c->z == PFS_CAMERA_Z && c->x == 400 && c->zoom == 2,
              "reset_view zeroes angles, restores z, keeps x and zoom");
        c->x = 160; c->y = 120; c->zoom = 1;

        /* perspective */
        CHECK(pfs_camera_toggle_projection() == PFS_PERSPECTIVE && c->projection == PFS_PERSPECTIVE,
              "toggle switches to perspective");
        CHECK(pfs_camera_project(170, 100, 0, &sx, &sy) == 0 && fabsf(sx - 170) < 0.01f && fabsf(sy - 100) < 0.01f,
              "perspective: z = 0 plane is 1:1 from the default height (%.3f, %.3f)", sx, sy);
        float near_z = 2 * PFS_LAYER_DEPTH, expect = 160 + 10 * PFS_CAMERA_Z / (PFS_CAMERA_Z - near_z);
        pfs_camera_project(170, 120, near_z, &sx, &sy);
        CHECK(fabsf(sx - expect) < 0.01f, "perspective: nearer planes look bigger (%.3f, want %.3f)", sx, expect);
        CHECK(pfs_camera_project(170, 120, PFS_CAMERA_Z + 10, &sx, &sy) == -1, "perspective: point behind the camera is off screen");
        c->x = 400; c->y = 300; c->z = 300; c->roll = -0.3f; c->zoom = 1.5f;
        pfs_camera_look_at(100, 50, near_z);
        pfs_camera_project(100, 50, near_z, &sx, &sy);
        CHECK(fabsf(sx - 160) < 0.01f && fabsf(sy - 120) < 0.01f,
              "perspective: look_at centres the target (%.3f, %.3f)", sx, sy);
        pfs_camera_reset_view();
        c->x = 160; c->y = 120; c->zoom = 1;
        CHECK(pfs_camera_toggle_projection() == PFS_ORTHOGRAPHIC, "toggle switches back to orthographic");
    }

    /* ---- observer */
    {
        pfs_observer *o = pfs_observer_get();
        CHECK(o && o->image == NULL && o->visible == 1, "observer starts with no image, visible");
        pfs_image *img = pfs_image_create(8, 4, NULL, 0);
        CHECK(pfs_observer_set(img, 4, 3) == o && o->image == img && o->hot_x == 4 && o->hot_y == 3,
              "observer_set sets image and hotspot");
        pfs_image_free(img);
        CHECK(o->image == NULL, "freeing the observer's image clears it");
    }

    /* ---- painting */
    {
        static uint8_t clear[16 * 16 * 4];
        pfs_image *img = pfs_image_create(16, 16, clear, 0);
        pfs_image_paint_circle(img, 8, 8, 3, 0xFF0000FF);
        CHECK(pfs_image_pixel(img, 8, 8) == 0xFF0000FF && pfs_image_pixel(img, 6, 6) == 0xFF0000FF,
              "opaque circle paints its inside");
        CHECK(pfs_image_pixel(img, 4, 8) == 0 && pfs_image_pixel(img, 5, 5) == 0 &&
              pfs_image_pixel(img, 11, 8) == 0, "pixels with centres outside the radius are untouched");
        pfs_image_paint_circle(img, 8, 8, 1, 0x0000FF80);
        CHECK(pfs_image_pixel(img, 8, 8) == 0x7F0080FF, "half-alpha blue over red blends (%08X)",
              pfs_image_pixel(img, 8, 8));
        pfs_image_paint_circle(img, 2, 2, 1, 0x00FF0080);
        CHECK(pfs_image_pixel(img, 2, 2) == 0x00FF0080, "half-alpha onto transparent keeps colour (%08X)",
              pfs_image_pixel(img, 2, 2));
        pfs_image_paint_circle(img, 0, 0, 4, 0xFFFFFFFF);
        CHECK(pfs_image_pixel(img, 15, 15) == 0, "non-repeating image does not wrap");
        pfs_image_paint_circle(img, 8, 8, 2, 0x00000000);
        CHECK(pfs_image_pixel(img, 8, 8) == 0x7F0080FF, "zero alpha paints nothing");
        pfs_image_free(img);

        pfs_image *tile = pfs_image_create(16, 16, clear, PFS_IMAGE_REPEAT);
        pfs_image_paint_circle(tile, 0, 0, 2, 0x112233FF);
        CHECK(pfs_image_pixel(tile, 15, 15) == 0x112233FF && pfs_image_pixel(tile, 0, 0) == 0x112233FF &&
              pfs_image_pixel(tile, -1, -1) == 0x112233FF, "repeating image wraps across edges");

        pfs_layer *l = pfs_layer_background(-5, tile, 0);
        l->offset_x = 100; l->offset_y = 50;
        float ix, iy;
        CHECK(pfs_layer_image_point(l, 104, 52, &ix, &iy) && fabsf(ix - 4) < 1e-3f && fabsf(iy - 2) < 1e-3f,
              "layer world point maps to image pixels (%.2f, %.2f)", ix, iy);
        pfs_layer_paint_circle(l, 104, 52, 1, 0xABCDEFFF);
        CHECK(pfs_image_pixel(tile, 4, 2) == 0xABCDEFFF && pfs_image_pixel(tile, 3, 1) == 0xABCDEFFF &&
              pfs_image_pixel(tile, 5, 2) == 0, "layer paint lands at the world point");
        pfs_layer *s = pfs_layer_sprites(-4, 0);
        CHECK(!pfs_layer_image_point(s, 0, 0, &ix, &iy), "sprite layers have no paintable image");
        pfs_layer_free(s);
        pfs_layer_free(l);
        pfs_image_free(tile);
    }

    /* ---- image fonts and UI images */
    {
        static uint8_t clear[64 * 16 * 4];
        pfs_image *fimg = pfs_image_create(64, 16, clear, 0);
        pfs_glyph g[] = {
            { 'A', fimg, 0, 0, 5 }, { 'a', fimg, 8, 0, 4 }, { ' ', fimg, 16, 0, 3 },
            { 'B', fimg, 60, 0, 8 },          /* runs off the image: skipped */
            { 'C', NULL, 0, 0, 5 },           /* no image: skipped */
            { 'A', fimg, 24, 0, 6 },          /* later entry wins */
        };
        CHECK(pfs_font_define(PFS_MAX_FONTS, 8, g, 1) == -1 && pfs_font_define(0, 0, g, 1) == -1,
              "font_define rejects a bad index or height");
        CHECK(pfs_font_define(2, 8, g, 6) == 3 && pfs_font_height(2) == 8,
              "font_define counts the valid characters (3)");
        CHECK(pfs_font_width(2, "Aa A") == 6 + 4 + 3 + 6, "width adds character widths (%d)",
              pfs_font_width(2, "Aa A"));
        CHECK(pfs_font_width(2, "AxBzC") == 6, "undefined characters take no space");
        CHECK(pfs_font_width(2, "a\nAAA\r\nA\rAA") == 18, "width is the widest line (CR, LF, CRLF)");
        CHECK(pfs_font_width(3, "A") == 0 && pfs_font_height(3) == 0, "undefined font has no size");
        pfs_layer *ui = pfs_layer_ui(9);
        CHECK(pfs_font_write(ui, 2, 10, 10, "AaA") == 16 && pfs_font_writef(NULL, 2, 0, 0, "%s%d", "A", 7) == 6,
              "font_write queues text and returns its width");
        pfs_layer *wl = pfs_layer_sprites(-2, 0);
        CHECK(pfs_font_write(wl, 2, 0, 0, "A") == 0, "font_write refuses non-UI layers");
        pfs_layer_free(wl);

        pfs_sprite *ui_img = pfs_ui_image(ui, fimg, 12, 34);
        CHECK(ui_img && ui_img->x == 12 && ui_img->y == 34 && ui_img->hot_x == 0 && ui_img->hot_y == 0 &&
              ui_img->width == 64 && ui_img->height == 16 && ui_img->frames->image == fimg,
              "ui_image: top-left placement at the image's size");
        pfs_image *other = pfs_image_create(8, 4, NULL, 0);
        pfs_ui_image_set(ui_img, other);
        CHECK(ui_img->frames->image == other && ui_img->width == 8 && ui_img->height == 4,
              "ui_image_set swaps the image and size");
        pfs_sprite_free(ui_img);
        pfs_image_free(other);
        pfs_layer_free(ui);                     /* its queued text is dropped */

        pfs_image_free(fimg);
        CHECK(pfs_font_width(2, "Aa") == 0, "freeing a font's image removes its characters");
        CHECK(pfs_font_define(2, 0, NULL, 0) == 0 && pfs_font_height(2) == 0, "count 0 clears a font");
    }

    /* ---- painting sprites */
    {
        static uint8_t clear[16 * 16 * 4];
        /* 4x2 frame: row 0 = red, green, blue, clear; row 1 = white x4.
         * Hotspot (1, 1). */
        static const uint8_t art[4 * 2 * 4] = {
            255,0,0,255,  0,255,0,255,  0,0,255,255,  0,0,0,0,
            255,255,255,255, 255,255,255,255, 255,255,255,255, 255,255,255,255 };
        pfs_image *sheet = pfs_image_create(4, 2, art, 0);
        static pfs_frame fr[1];
        fr[0] = (pfs_frame){ sheet, 0, 0, 4, 2, 1, 1 };
        pfs_layer *sl = pfs_layer_sprites(-3, 0);
        pfs_sprite *st = pfs_sprite_new(sl, fr, 1);
        pfs_image *img = pfs_image_create(16, 16, clear, 0);

        pfs_image_paint_sprite(img, st, 8, 8);
        CHECK(pfs_image_pixel(img, 7, 7) == 0xFF0000FF && pfs_image_pixel(img, 8, 7) == 0x00FF00FF &&
              pfs_image_pixel(img, 9, 7) == 0x0000FFFF && pfs_image_pixel(img, 10, 7) == 0 &&
              pfs_image_pixel(img, 7, 8) == 0xFFFFFFFF && pfs_image_pixel(img, 6, 7) == 0 &&
              pfs_image_pixel(img, 7, 9) == 0, "sprite stamp puts its hotspot at x, y");

        pfs_image_free(img); img = pfs_image_create(16, 16, clear, 0);
        st->flip_x = 1;
        pfs_image_paint_sprite(img, st, 8, 8);
        CHECK(pfs_image_pixel(img, 5, 7) == 0 && pfs_image_pixel(img, 6, 7) == 0x0000FFFF &&
              pfs_image_pixel(img, 8, 7) == 0xFF0000FF, "flipped stamp mirrors like the renderer");
        st->flip_x = 0;

        pfs_image_free(img); img = pfs_image_create(16, 16, clear, 0);
        st->scale = 2;
        pfs_image_paint_sprite(img, st, 8, 8);
        CHECK(pfs_image_pixel(img, 6, 6) == 0xFF0000FF && pfs_image_pixel(img, 7, 7) == 0xFF0000FF &&
              pfs_image_pixel(img, 8, 6) == 0x00FF00FF && pfs_image_pixel(img, 6, 8) == 0xFFFFFFFF &&
              pfs_image_pixel(img, 6, 10) == 0, "scaled stamp is nearest-neighbour");
        st->scale = 1;

        pfs_image_free(img); img = pfs_image_create(16, 16, clear, 0);
        st->tint = 0x808080; st->alpha = 0.5f; st->visible = 0;
        pfs_image_paint_sprite(img, st, 8, 8);
        CHECK(pfs_image_pixel(img, 7, 7) == 0x80000080, "tint and alpha apply, hidden sprites stamp (%08X)",
              pfs_image_pixel(img, 7, 7));
        st->tint = 0xffffff; st->alpha = 1; st->visible = 1;

        pfs_image *tile = pfs_image_create(16, 16, clear, PFS_IMAGE_REPEAT);
        pfs_layer *bg = pfs_layer_background(-5, tile, PFS_REPEAT_X | PFS_REPEAT_Y);
        bg->offset_x = 100;
        st->x = 100; st->y = 0;                     /* image pixel (0, 0) */
        pfs_layer_paint_sprite(bg, st);
        CHECK(pfs_image_pixel(tile, 15, 15) == 0xFF0000FF && pfs_image_pixel(tile, 0, 15) == 0x00FF00FF &&
              pfs_image_pixel(tile, 15, 0) == 0xFFFFFFFF, "layer stamp lands at the sprite's x/y and wraps");

        pfs_image_paint_sprite(sheet, st, 2, 1);    /* source == destination */
        CHECK(pfs_image_pixel(sheet, 1, 0) == 0xFF0000FF && pfs_image_pixel(sheet, 2, 0) == 0x00FF00FF,
              "stamping a sprite onto its own sheet reads the original pixels");

        pfs_layer_free(bg);
        pfs_layer_free(sl);
        pfs_image_free(tile);
        pfs_image_free(img);
        pfs_image_free(sheet);
    }

    /* ---- brightness */
    CHECK(pfs_scene_brightness() == 1.0f && pfs_ui_brightness() == 1.0f, "brightness defaults to 1");
    pfs_set_brightness(0.25f);
    CHECK(pfs_scene_brightness() == 0.25f && pfs_ui_brightness() == 0.25f, "set_brightness sets both");
    pfs_set_scene_brightness(-1);
    pfs_set_ui_brightness(1.5f);
    CHECK(pfs_scene_brightness() == 0.0f && pfs_ui_brightness() == 1.5f, "scene/UI set separately; negative = 0");
    pfs_set_brightness(1);

    /* ---- sound effects from the pack are checked in update(); here the
     * in-memory test samples. Trigger example from the spec: level 0.8 at
     * volume 0.9 needs |value| >= 0.8 / 0.9 * 32768 = 29127.1 */
    static const int spikes[5] = { 29128, 29126, -29128, 32767, 30000 };
    for (int i = 0; i < 5; i++) {
        make_spike_wav(sfx_wav[i], spikes[i]);
        sfx[i] = pfs_sound_load_memory(sfx_wav[i], sizeof sfx_wav[i]);
    }
    CHECK(sfx[0] && sfx[4], "in-memory WAV sounds load");
    CHECK(sfx[0] && fabs(pfs_sound_length(sfx[0]) - 0.1) < 1e-6, "sound length 0.1 s");
    CHECK(sfx[0] && pfs_sound_sample_rate(sfx[0]) == 22050 && pfs_sound_channels(sfx[0]) == 1 &&
          fabs(pfs_sound_length(sfx[0]) - 0.1) < 1e-6, "sound rate, channels and length");
    CHECK(sfx[0] && pfs_sound_volume(sfx[0]) == 1.0f && pfs_sound_trigger(sfx[0]) == 0.0f,
          "sound defaults: volume 1, trigger disabled");

    /* ---- music */
    make_wav();
    tone = pfs_music_load_memory(wav, sizeof wav, 1);
    CHECK(tone != NULL, "in-memory WAV loads");
    CHECK(pfs_music_sample_rate(tone) == 22050, "WAV rate 22050");
    CHECK(fabs(pfs_music_length(tone) - 5512 / 22050.0) < 1e-9, "WAV length 5512 frames (%.5f s)", pfs_music_length(tone));
    pfs_music_set_volume(0.0f);           /* level must not depend on volume */
    pfs_music_play(tone, 1);
    CHECK(pfs_music_playing() && pfs_music_current() == tone, "playing after play()");
    return 0;
}

static void update(void *u, float dt)
{
    double t = pfs_time();
    static int stage = 0;
    static double max_pos = 0;
    static float max_level = 0;
    static double t0;
    static int flagged[5];
    static float top[5];
    static int m1_flagged[4];
    static float m1_top[4];

    if (stage == 0) {                       /* looping for ~0.8 s */
        double pos = pfs_music_position();
        if (pos > max_pos) max_pos = pos;
        if (pfs_music_level() > max_level) max_level = pfs_music_level();
        if (t > 0.8) {
            CHECK(pfs_music_playing(), "looping track still playing after 3 loops");
            CHECK(max_pos > 0.15 && max_pos < 0.25, "position stays within track length when looping (max %.3f)", max_pos);
            CHECK(max_level > 0.4f && max_level < 0.55f, "level reflects sample amplitude ~0.5 at volume 0 (%.3f)", max_level);
            uint64_t s = pfs_music_position_samples();
            double p = pfs_music_position();
            CHECK(fabs(s - p * 22050) < 300, "samples (%llu) match position*rate (%.0f)", (unsigned long long)s, p * 22050);
            pfs_music_set_volume(1.0f);
            CHECK(pfs_music_volume() == 1.0f, "volume set");
            pfs_music_play(tone, 0);        /* restart, no loop */
            CHECK(pfs_music_position() < 0.05, "play() restarts from the top (%.3f)", pfs_music_position());
            stage = 1;
        }
    } else if (stage == 1) {
        if (t > 1.4) {                      /* 0.6 s later: 0.25 s track must have ended */
            CHECK(!pfs_music_playing(), "non-looping track stops at its end");
            CHECK(pfs_music_level() == 0.0f, "level is 0 when stopped");
            pfs_music_play(tone, 1);
            pfs_music_stop();
            CHECK(!pfs_music_playing() && pfs_music_position() == 0, "stop() stops");
            pfs_music_play(tone, 1);        /* free while playing must be safe */
            pfs_music_free(tone);
            CHECK(!pfs_music_playing(), "freeing the current track stops it");

            for (int i = 0; i < 4; i++) {   /* the threshold example */
                pfs_sound_set_volume(sfx[i], 0.9f);
                pfs_sound_set_trigger(sfx[i], i == 3 ? 0.0f : 0.8f);   /* 3: disabled */
                pfs_sound_play(sfx[i], 0);
            }
            pfs_sound_play(sfx[0], 0);      /* overlapping instance */
            CHECK(pfs_sound_playing(sfx[0]) == 2, "a sound can overlap itself (%d instances)", pfs_sound_playing(sfx[0]));
            stage = 2;
            t0 = t;
        }
    } else if (stage == 2) {                /* watch the flags for 0.4 s */
        for (int i = 0; i < 4; i++) {
            if (pfs_sound_triggered(sfx[i])) flagged[i]++;
            if (pfs_sound_level(sfx[i]) > top[i]) top[i] = pfs_sound_level(sfx[i]);
        }
        if (t - t0 > 0.4) {
            CHECK(flagged[0] >= 1 && flagged[0] <= 2, "29128 x 0.9 reaches 0.8: flagged (%d frames)", flagged[0]);
            CHECK(flagged[1] == 0, "29126 x 0.9 stays under 0.8: not flagged");
            CHECK(flagged[2] >= 1, "negative peak -29128 x 0.9 is flagged too");
            CHECK(flagged[3] == 0, "trigger 0 = disabled, even at full scale");
            CHECK(fabsf(top[0] - 29128 / 32768.0f * 0.9f) < 1e-4f, "level = peak x volume (%.5f)", top[0]);
            CHECK(fabsf(top[3] - 32767 / 32768.0f * 0.9f) < 1e-4f, "level is reported with the trigger disabled (%.5f)", top[3]);
            CHECK(!pfs_sound_playing(sfx[0]) && !pfs_sound_triggered(sfx[0]), "one-shots end; flag clears afterwards");

            pfs_sound_set_trigger(sfx[4], 0.5f);
            pfs_sound_play(sfx[4], 1);      /* loop: spike once per 0.1 s */
            stage = 3;
            t0 = t;
        }
    } else if (stage == 3) {
        if (pfs_sound_triggered(sfx[4])) flagged[4]++;
        if (t - t0 > 0.55) {
            CHECK(pfs_sound_playing(sfx[4]) == 1, "looping sound keeps playing");
            CHECK(flagged[4] >= 4 && flagged[4] <= 6, "looping sound flags once per loop (%d in 0.55 s)", flagged[4]);
            pfs_sound_set_volume(sfx[4], 0.25f);   /* 30000/32768 x 0.25 < 0.5 */
            stage = 4;
            t0 = t;
            flagged[4] = 0;
        }
    } else if (stage == 4) {
        if (t - t0 > 0.1 && pfs_sound_triggered(sfx[4])) flagged[4]++;
        if (t - t0 > 0.45) {
            CHECK(flagged[4] == 0, "turning the volume down stops it reaching the trigger");
            pfs_sound_stop(sfx[4]);
            CHECK(pfs_sound_playing(sfx[4]) == 0, "stop() stops every instance");
            pfs_sound_play(sfx[0], 1);
            pfs_sound_play(sfx[1], 1);
            pfs_sound_stop_all();
            CHECK(!pfs_sound_playing(sfx[0]) && !pfs_sound_playing(sfx[1]), "stop_all()");
            pfs_sound_play(sfx[2], 1);
            pfs_sound_free(sfx[2]);         /* free while playing must be safe */
            CHECK(pfs_sound_play(NULL, 0) == -1, "play(NULL) fails cleanly");

            /* Same threshold sounds again at master volume 0: flags and
             * levels must be identical to the run at master 1. */
            CHECK(pfs_master_volume() == 1.0f, "master volume defaults to 1");
            pfs_set_master_volume(0.0f);
            CHECK(pfs_master_volume() == 0.0f, "master volume set to 0");
            for (int i = 0; i < 4; i++) {
                m1_flagged[i] = flagged[i]; m1_top[i] = top[i];
                flagged[i] = 0; top[i] = 0;
                if (i != 2) pfs_sound_play(sfx[i], 0);   /* sfx[2] was freed above */
            }
            stage = 5;
            t0 = t;
        }
    } else if (stage == 5) {
        for (int i = 0; i < 4; i++) {
            if (i == 2) continue;
            if (pfs_sound_triggered(sfx[i])) flagged[i]++;
            if (pfs_sound_level(sfx[i]) > top[i]) top[i] = pfs_sound_level(sfx[i]);
        }
        if (t - t0 > 0.4) {
            CHECK(flagged[0] == m1_flagged[0] && flagged[1] == m1_flagged[1] && flagged[3] == m1_flagged[3],
                  "master 0: same trigger flags as master 1 (%d %d %d vs %d %d %d)",
                  flagged[0], flagged[1], flagged[3], m1_flagged[0], m1_flagged[1], m1_flagged[3]);
            CHECK(top[0] == m1_top[0] && top[1] == m1_top[1] && top[3] == m1_top[3],
                  "master 0: same sound levels as master 1 (%.5f vs %.5f)", top[0], m1_top[0]);
            pfs_set_master_volume(2.0f);
            CHECK(pfs_master_volume() == 1.0f, "master volume clamps to 0..1");

            /* ---- music seek, on a WAV that is silent then loud */
            pfs_music_seek(0.5);            /* nothing playing: ignored */
            make_halves_wav();
            halves = pfs_music_load_memory(halves_wav, sizeof halves_wav, 0);
            CHECK(halves != NULL, "seek test WAV loads");
            pfs_music_set_volume(0.0f);     /* level is measured before volume */
            pfs_music_play(halves, 0);
            pfs_music_seek(0.75);
            CHECK(fabs(pfs_music_position() - 0.75) < 1e-3, "seek: position is the new point at once (%.4f)",
                  pfs_music_position());
            max_level = 0;
            stage = 6;
            t0 = t;
        }
    } else if (stage == 6) {                /* in the loud half */
        if (t - t0 > 0.05 && pfs_music_level() > max_level) max_level = pfs_music_level();
        if (t - t0 > 0.15) {
            double pos = pfs_music_position();
            CHECK(max_level > 0.45f, "seek forward plays the loud half (level %.3f)", max_level);
            CHECK(pos > 0.8 && pos < 0.98, "position carries on from the seek point (%.3f)", pos);
            pfs_music_seek(0.1);            /* back into the silent half */
            CHECK(fabs(pfs_music_position() - 0.1) < 1e-3, "seek backwards: position %.4f", pfs_music_position());
            max_level = 0;
            stage = 7;
            t0 = t;
        }
    } else if (stage == 7) {
        /* skip the first block or two: those were already mixed before the seek */
        if (t - t0 > 0.06 && pfs_music_level() > max_level) max_level = pfs_music_level();
        if (t - t0 > 0.25) {
            CHECK(max_level == 0.0f, "seek backwards plays the silent half (level %.3f)", max_level);
            pfs_music_seek_samples(16537);
            CHECK(pfs_music_position_samples() == 16537, "seek_samples: position_samples %llu",
                  (unsigned long long)pfs_music_position_samples());
            pfs_music_seek(5.0);            /* past the end, not looping */
            stage = 8;
            t0 = t;
        }
    } else if (stage == 8) {
        if (t - t0 > 0.15) {
            CHECK(!pfs_music_playing(), "seek past the end of a non-looping track ends it");
            pfs_music_play(halves, 1);
            pfs_music_seek(1.25);           /* 1 s track, looping: wraps to 0.25 */
            CHECK(fabs(pfs_music_position() - 0.25) < 1e-3, "looping track: seek wraps (%.4f)", pfs_music_position());
            pfs_music_seek(-3);
            CHECK(pfs_music_position() < 1e-6, "negative seek goes to the start");
            pfs_music_free(halves);

            /* OGG (streamed): seek into the pack's theme */
            seek_pack = open_test_pack();
            pfs_music *theme = seek_pack ? pfs_pack_music(seek_pack, "theme") : NULL;
            pfs_music_play(theme, 1);
            double before = pfs_time();
            pfs_music_seek(12.0);
            seek_cost = pfs_time() - before;
            CHECK(fabs(pfs_music_position() - 12.0) < 1e-3, "OGG seek: position %.4f", pfs_music_position());
            CHECK(seek_cost < 0.02, "OGG seek takes %.2f ms", seek_cost * 1000);
            max_level = 0;
            stage = 9;
            t0 = t;
        }
    } else if (stage == 9) {
        if (pfs_music_level() > max_level) max_level = pfs_music_level();
        if (t - t0 > 0.25) {
            double pos = pfs_music_position();
            CHECK(pfs_music_playing() && pos > 12.15 && pos < 12.4, "OGG plays on from the seek point (%.3f)", pos);
            CHECK(max_level > 0.05f, "OGG is audible after the seek (level %.3f)", max_level);
            pfs_pack_free(seek_pack);
            pfs_quit();
        }
    }
}

int main(int argc, char **argv)
{
    pack_path = argc > 1 ? argv[1] : "bin/walk.pfs";
    pfs_config cfg = pfs_default_config();
    cfg.title = "pfs test";
    cfg.window_scale = 1;
    pfs_callbacks cb = { init, update, NULL };
    int rc = pfs_run(&cfg, &cb, NULL);
    CHECK(rc == 0, "pfs_run returned 0");
    printf("%s (%d failure%s)\n", failures ? "FAILED" : "PASSED", failures, failures == 1 ? "" : "s");
    return failures ? 1 : 0;
}
