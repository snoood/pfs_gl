/*
 * test_engine - automated checks for music playback and asset packs.
 * Run via ctest (uses SDL's offscreen video + disk audio drivers so it
 * needs no display or speakers):   ctest --test-dir build
 *
 *   test_engine <pack.pfs>
 *
 * Music is tested with a tiny synthetic WAV (0.25 s, 22050 Hz, mono) built
 * in memory, so the test also covers WAV loading and resampling.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pfs/pfs.h"

static int failures;
#define CHECK(cond, ...) do { if (!(cond)) { failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); \
    printf(__VA_ARGS__); printf("\n"); } else { printf("ok   "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static const char *pack_path;
static pfs_music *tone;
static unsigned char wav[44 + 22050 / 4 * 2];

static void put32(unsigned char *p, unsigned v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }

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

static int init(void *u)
{
    /* ---- pack */
    pfs_pack *p = pfs_pack_load(pack_path);
    CHECK(p != NULL, "pack loads (%s)", pack_path);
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
            stage = 2;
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
