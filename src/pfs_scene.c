/* pfs_scene.c - layers, sprites, camera and lights (the scene graph). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pfs_internal.h"

void scene_init(void)
{
    G.camera.zoom = 1.0f;
    G.camera.x = G.cfg.virtual_width * 0.5f;
    G.camera.y = G.cfg.virtual_height * 0.5f;
    G.camera.z = PFS_CAMERA_Z;
    G.observer.visible = 1;
    G.ambient[0] = G.ambient[1] = G.ambient[2] = 1.0f;
    G.bright_scene = G.bright_ui = 1.0f;
    G.pad_deadzone = 0.2f;
    memset(G.axes, 0, sizeof G.axes);
}

void scene_shutdown(void)
{
    while (G.layer_count) pfs_layer_free(G.layers[G.layer_count - 1]);
    free(G.layers);
    G.layers = NULL;
    G.layer_cap = 0;
}

/* ---------------------------------------------------------------- layers */

static pfs_layer *layer_new(pfs_layer_kind kind, int z, pfs_image *img, int flags)
{
    pfs_layer *l = calloc(1, sizeof *l);
    if (!l) return NULL;
    l->kind = kind;
    l->z = z;
    l->visible = 1;
    l->alpha = 1.0f;
    l->tint = 0xFFFFFF;
    l->flags = flags;
    l->image = img;
    l->scroll_x = l->scroll_y = 1.0f;

    if (G.layer_count == G.layer_cap) {
        int cap = G.layer_cap ? G.layer_cap * 2 : 16;
        pfs_layer **n = realloc(G.layers, sizeof *n * cap);
        if (!n) { free(l); return NULL; }
        G.layers = n; G.layer_cap = cap;
    }
    G.layers[G.layer_count++] = l;
    return l;
}

pfs_layer *pfs_layer_background(int z, pfs_image *img, int flags)
{
    return layer_new(PFS_LAYER_BACKGROUND, z, img, flags);
}

pfs_layer *pfs_layer_effect(int z, pfs_image *img, int flags)
{
    return layer_new(PFS_LAYER_EFFECT, z, img, flags);
}

pfs_layer *pfs_layer_sprites(int z, int flags)
{
    return layer_new(PFS_LAYER_SPRITES, z, NULL, flags);
}

pfs_layer *pfs_layer_ui(int z)
{
    return layer_new(PFS_LAYER_UI, z, NULL, 0);
}

void pfs_layer_free(pfs_layer *l)
{
    if (!l) return;
    while (l->sprite_count) pfs_sprite_free(l->sprites[l->sprite_count - 1]);
    font_forget_layer(l);
    free(l->sprites);
    for (int i = 0; i < G.layer_count; i++)
        if (G.layers[i] == l) {
            memmove(&G.layers[i], &G.layers[i + 1], sizeof *G.layers * (G.layer_count - i - 1));
            G.layer_count--;
            break;
        }
    free(l);
}

/* --------------------------------------------------------------- sprites */

pfs_sprite *pfs_sprite_new(pfs_layer *layer, const pfs_frame *frames, int count)
{
    if (!layer || (layer->kind != PFS_LAYER_SPRITES && layer->kind != PFS_LAYER_UI)) {
        fprintf(stderr, "pfs: pfs_sprite_new needs a sprite or UI layer\n");
        return NULL;
    }
    pfs_sprite *s = calloc(1, sizeof *s);
    if (!s) return NULL;
    s->frames = frames;
    s->frame_count = count;
    s->visible = 1;
    s->alpha = 1.0f;
    s->tint = 0xFFFFFF;
    s->scale = 1.0f;
    s->layer = layer;
    if (frames && count > 0) {
        s->width = frames[0].w;  s->height = frames[0].h;
        s->hot_x = frames[0].hot_x; s->hot_y = frames[0].hot_y;
    }
    if (layer->sprite_count == layer->sprite_cap) {
        int cap = layer->sprite_cap ? layer->sprite_cap * 2 : 32;
        pfs_sprite **n = realloc(layer->sprites, sizeof *n * cap);
        if (!n) { free(s); return NULL; }
        layer->sprites = n; layer->sprite_cap = cap;
    }
    layer->sprites[layer->sprite_count++] = s;
    return s;
}

void pfs_sprite_free(pfs_sprite *s)
{
    if (!s) return;
    pfs_layer *l = s->layer;
    for (int i = 0; i < l->sprite_count; i++)
        if (l->sprites[i] == s) {
            memmove(&l->sprites[i], &l->sprites[i + 1], sizeof *l->sprites * (l->sprite_count - i - 1));
            l->sprite_count--;
            break;
        }
    free(s);
}

void pfs_ui_image_set(pfs_sprite *s, pfs_image *img)
{
    if (!s) return;
    s->image_frame = (pfs_frame){ img, 0, 0, img ? img->w : 0, img ? img->h : 0, 0, 0 };
    s->frames = &s->image_frame;
    s->frame_count = 1;
    s->frame = 0;
    s->anim_fps = 0; s->anim_count = 0;
    s->width = s->image_frame.w; s->height = s->image_frame.h;
    s->hot_x = s->hot_y = 0;
}

pfs_sprite *pfs_ui_image(pfs_layer *layer, pfs_image *img, float x, float y)
{
    pfs_sprite *s = pfs_sprite_new(layer, NULL, 0);
    if (!s) return NULL;
    pfs_ui_image_set(s, img);
    s->x = x; s->y = y;
    return s;
}

void pfs_sprite_play(pfs_sprite *s, int first, int count, float fps)
{
    if (!s) return;
    if (s->anim_first == first && s->anim_count == count && s->anim_fps == fps) return;
    s->anim_first = first;
    s->anim_count = count;
    s->anim_fps = fps;
    s->anim_time = 0;
    s->frame = first;
}

pfs_rect pfs_sprite_box(const pfs_sprite *s)
{
    pfs_rect r = { s->x - s->hot_x * s->scale, s->y - s->hot_y * s->scale,
                   s->width * s->scale, s->height * s->scale };
    return r;
}

int pfs_sprite_overlap(const pfs_sprite *a, const pfs_sprite *b)
{
    pfs_rect p = pfs_sprite_box(a), q = pfs_sprite_box(b);
    return p.x < q.x + q.w && q.x < p.x + p.w && p.y < q.y + q.h && q.y < p.y + p.h;
}

/* ---------------------------------------------------------- camera/light */

pfs_observer *pfs_observer_get(void) { return &G.observer; }

pfs_observer *pfs_observer_set(pfs_image *img, float hot_x, float hot_y)
{
    G.observer.image = img;
    G.observer.hot_x = hot_x;
    G.observer.hot_y = hot_y;
    return &G.observer;
}


void pfs_set_ambient(uint32_t color, float level)
{
    pfs_rgb(color, G.ambient);
    for (int i = 0; i < 3; i++) G.ambient[i] *= level;
}

pfs_light *pfs_light_add(float x, float y, uint32_t color, float intensity, float radius)
{
    for (int i = 0; i < PFS_MAX_LIGHTS; i++)
        if (!G.light_used[i]) {
            G.light_used[i] = 1;
            pfs_light *l = &G.lights[i];
            l->x = x; l->y = y; l->color = color;
            l->intensity = intensity; l->radius = radius > 0 ? radius : 64;
            l->enabled = 1;
            return l;
        }
    fprintf(stderr, "pfs: out of lights (max %d)\n", PFS_MAX_LIGHTS);
    return NULL;
}

void pfs_light_free(pfs_light *l)
{
    if (!l) return;
    int i = (int)(l - G.lights);
    if (i >= 0 && i < PFS_MAX_LIGHTS) { G.light_used[i] = 0; l->enabled = 0; }
}

/* ------------------------------------------------------------------ tick */

void scene_tick(float dt)
{
    for (int i = 0; i < G.layer_count; i++) {
        pfs_layer *l = G.layers[i];
        for (int j = 0; j < l->sprite_count; j++) {
            pfs_sprite *s = l->sprites[j];
            if (s->anim_fps <= 0 || s->anim_count <= 0) continue;
            s->anim_time += dt;
            int step = (int)(s->anim_time * s->anim_fps);
            s->frame = s->anim_first + step % s->anim_count;
        }
    }

    /* Keep the camera inside its bounds (if set). */
    pfs_camera *c = &G.camera;
    if (c->zoom <= 0.01f) c->zoom = 0.01f;
    if (c->bounds_w > 0 && c->bounds_h > 0) {
        float hw = G.cfg.virtual_width * 0.5f / c->zoom;
        float hh = G.cfg.virtual_height * 0.5f / c->zoom;
        float x0 = c->bounds_x + hw, x1 = c->bounds_x + c->bounds_w - hw;
        float y0 = c->bounds_y + hh, y1 = c->bounds_y + c->bounds_h - hh;
        c->x = x0 > x1 ? (c->bounds_x + c->bounds_w * 0.5f) : (c->x < x0 ? x0 : c->x > x1 ? x1 : c->x);
        c->y = y0 > y1 ? (c->bounds_y + c->bounds_h * 0.5f) : (c->y < y0 ? y0 : c->y > y1 ? y1 : c->y);
    }
}
