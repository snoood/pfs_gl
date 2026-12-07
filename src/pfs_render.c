/*
 * pfs_render.c - the render pipeline.
 *
 * Every frame:
 *   1. Bind the off-screen "virtual screen" (an FBO at virtual resolution).
 *   2. World pass (lit): background + sprite layers, sorted by z (reversed,
 *      sprites only, for planes seen from behind), through
 *      the camera's orthographic projection. Lighting is evaluated per
 *      pixel in the fragment shader (ambient + point lights).
 *   3. Effect layers (unlit), sorted by z, same camera.
 *   4. UI layers (unlit), screen-space projection.
 *   5. Present: draw the virtual screen to the window, scaled up with
 *      nearest filtering and letterboxed, offset by screen shake; then the
 *      flash overlay, then debug text at native window resolution.
 *   6. Optional screenshot, then swap.
 *
 * All drawing goes through one batched quad renderer and one shader.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pfs_internal.h"
#include "pfs_math.h"

typedef struct vertex { float x, y, z, u, v, r, g, b, a; } vertex;

#define MAX_QUADS 4096

static struct {
    int ready;
    GLuint prog, vao, vbo;
    GLint u_mvp, u_tex, u_lit, u_bright, u_ambient, u_light_count, u_light_a, u_light_c;
    vertex verts[MAX_QUADS * 6];
    int count;              /* vertices queued */
    GLuint cur_tex;
    GLuint white_tex;
    GLuint font_tex; int font_w, font_h;
    GLuint fbo, fbo_tex;
    int vw, vh;
    pfs_layer **sorted;  int sorted_cap;
    pfs_sprite **ssort;  int ssort_cap;
} R;

static const char *VS =
    "#version 330 core\n"
    "layout(location=0) in vec3 a_pos;\n"
    "layout(location=1) in vec2 a_uv;\n"
    "layout(location=2) in vec4 a_col;\n"
    "uniform mat4 u_mvp;\n"
    "out vec2 v_uv; out vec4 v_col; out vec2 v_world;\n"
    "void main(){ v_uv=a_uv; v_col=a_col; v_world=a_pos.xy;\n"
    "  gl_Position=u_mvp*vec4(a_pos,1.0); }\n";

static const char *FS =
    "#version 330 core\n"
    "in vec2 v_uv; in vec4 v_col; in vec2 v_world;\n"
    "uniform sampler2D u_tex;\n"
    "uniform int  u_lit;\n"
    "uniform float u_bright;   /* brightness multiplier, 1 = normal */\n"
    "uniform vec3 u_ambient;\n"
    "uniform int  u_light_count;\n"
    "uniform vec4 u_light_a[" "32" "];  /* x, y, radius, intensity */\n"
    "uniform vec4 u_light_c[" "32" "];  /* r, g, b, unused */\n"
    "out vec4 frag;\n"
    "void main(){\n"
    "  vec4 c = texture(u_tex, v_uv) * v_col;\n"
    "  if (c.a <= 0.0) discard;\n"
    "  if (u_lit != 0) {\n"
    "    vec3 l = u_ambient;\n"
    "    for (int i = 0; i < u_light_count; i++) {\n"
    "      float d = distance(v_world, u_light_a[i].xy);\n"
    "      float f = clamp(1.0 - d / u_light_a[i].z, 0.0, 1.0);\n"
    "      l += u_light_c[i].rgb * u_light_a[i].w * f * f;\n"
    "    }\n"
    "    c.rgb *= l;\n"
    "  }\n"
    "  frag = vec4(c.rgb * u_bright, c.a);\n"
    "}\n";

static GLuint compile(GLenum type, const char *src)
{
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetShaderInfoLog(s, sizeof log, NULL, log);
        fprintf(stderr, "pfs: shader compile error:\n%s\n", log);
        glDeleteShader(s);
        return 0;
    }
    return s;
}

static void flush(void)
{
    if (!R.count) return;
    glBindTexture(GL_TEXTURE_2D, R.cur_tex);
    glBufferSubData(GL_ARRAY_BUFFER, 0, (GLsizeiptr)(sizeof(vertex) * R.count), R.verts);
    glDrawArrays(GL_TRIANGLES, 0, R.count);
    R.count = 0;
}

static void set_mvp(const mat4 *m, int lit, float bright)
{
    flush();
    glUniformMatrix4fv(R.u_mvp, 1, GL_FALSE, m->m);
    glUniform1i(R.u_lit, lit);
    glUniform1f(R.u_bright, bright);
}

/* Queue one axis-aligned quad. (x0,y0) top-left, (x1,y1) bottom-right. */
static void quad(GLuint tex, float x0, float y0, float x1, float y1, float z,
                 float u0, float v0, float u1, float v1, const float rgba[4])
{
    if (tex != R.cur_tex || R.count + 6 > MAX_QUADS * 6) {
        flush();
        R.cur_tex = tex;
    }
    vertex *v = &R.verts[R.count];
    vertex a = { x0, y0, z, u0, v0, rgba[0], rgba[1], rgba[2], rgba[3] };
    vertex b = { x1, y0, z, u1, v0, rgba[0], rgba[1], rgba[2], rgba[3] };
    vertex c = { x1, y1, z, u1, v1, rgba[0], rgba[1], rgba[2], rgba[3] };
    vertex d = { x0, y1, z, u0, v1, rgba[0], rgba[1], rgba[2], rgba[3] };
    v[0] = a; v[1] = b; v[2] = c;
    v[3] = a; v[4] = c; v[5] = d;
    R.count += 6;
}

static int make_fbo(int w, int h)
{
    glGenTextures(1, &R.fbo_tex);
    glBindTexture(GL_TEXTURE_2D, R.fbo_tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glGenFramebuffers(1, &R.fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, R.fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, R.fbo_tex, 0);
    int ok = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    return ok ? 0 : -1;
}

int render_init(void)
{
    fprintf(stderr, "pfs: OpenGL %s | %s\n",
            (const char *)glGetString(GL_VERSION), (const char *)glGetString(GL_RENDERER));

    GLuint vs = compile(GL_VERTEX_SHADER, VS), fs = compile(GL_FRAGMENT_SHADER, FS);
    if (!vs || !fs) return -1;
    R.prog = glCreateProgram();
    glAttachShader(R.prog, vs);
    glAttachShader(R.prog, fs);
    glLinkProgram(R.prog);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint ok = 0;
    glGetProgramiv(R.prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetProgramInfoLog(R.prog, sizeof log, NULL, log);
        fprintf(stderr, "pfs: shader link error:\n%s\n", log);
        return -1;
    }
    R.u_mvp = glGetUniformLocation(R.prog, "u_mvp");
    R.u_tex = glGetUniformLocation(R.prog, "u_tex");
    R.u_lit = glGetUniformLocation(R.prog, "u_lit");
    R.u_bright = glGetUniformLocation(R.prog, "u_bright");
    R.u_ambient = glGetUniformLocation(R.prog, "u_ambient");
    R.u_light_count = glGetUniformLocation(R.prog, "u_light_count");
    R.u_light_a = glGetUniformLocation(R.prog, "u_light_a");
    R.u_light_c = glGetUniformLocation(R.prog, "u_light_c");

    glGenVertexArrays(1, &R.vao);
    glBindVertexArray(R.vao);
    glGenBuffers(1, &R.vbo);
    glBindBuffer(GL_ARRAY_BUFFER, R.vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof R.verts, NULL, GL_DYNAMIC_DRAW);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(vertex), (void *)offsetof(vertex, x));
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(vertex), (void *)offsetof(vertex, u));
    glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(vertex), (void *)offsetof(vertex, r));
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glEnableVertexAttribArray(2);

    const uint8_t white[4] = { 255, 255, 255, 255 };
    glGenTextures(1, &R.white_tex);
    glBindTexture(GL_TEXTURE_2D, R.white_tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, white);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);

    R.font_tex = text_build_atlas(&R.font_w, &R.font_h);

    R.vw = G.cfg.virtual_width;
    R.vh = G.cfg.virtual_height;
    if (make_fbo(R.vw, R.vh) != 0) {
        fprintf(stderr, "pfs: could not create the virtual-screen framebuffer\n");
        return -1;
    }

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    R.ready = 1;
    return 0;
}

void render_shutdown(void)
{
    if (R.ready) {
        glDeleteFramebuffers(1, &R.fbo);
        glDeleteTextures(1, &R.fbo_tex);
        glDeleteTextures(1, &R.white_tex);
        glDeleteTextures(1, &R.font_tex);
        glDeleteBuffers(1, &R.vbo);
        glDeleteVertexArrays(1, &R.vao);
        glDeleteProgram(R.prog);
    }
    free(R.sorted);
    free(R.ssort);
    memset(&R, 0, sizeof R);
}

/* ------------------------------------------------------------ layer draw */

static void layer_rgba(const pfs_layer *l, float out[4])
{
    pfs_rgb(l->tint, out);
    out[3] = l->alpha;
}

/* The part of plane z = pz the screen covers: the corner rays meet it
 * in a quadrilateral; return its bounding box (capped when the plane is
 * seen nearly edge-on) and the point seen at the screen centre. */
#define VIEW_LIMIT 32768.0f
static void view_rect(float pz, float *x0, float *y0, float *x1, float *y1, float *fx, float *fy)
{
    const pfs_camera *c = &G.camera;
    float hw = R.vw * 0.5f, hh = R.vh * 0.5f;
    if (!camera_plane_point(0, 0, pz, fx, fy)) { *fx = c->x; *fy = c->y; }
    float lx = *fx - VIEW_LIMIT, ly = *fy - VIEW_LIMIT, ux = *fx + VIEW_LIMIT, uy = *fy + VIEW_LIMIT;
    *x0 = ux; *y0 = uy; *x1 = lx; *y1 = ly;
    static const float cs[4][2] = { {-1, -1}, {1, -1}, {1, 1}, {-1, 1} };
    for (int i = 0; i < 4; i++) {
        float wx, wy;
        if (!camera_plane_point(cs[i][0] * hw, cs[i][1] * hh, pz, &wx, &wy)) {
            *x0 = lx; *y0 = ly; *x1 = ux; *y1 = uy;
            return;
        }
        if (wx < *x0) *x0 = wx;
        if (wx > *x1) *x1 = wx;
        if (wy < *y0) *y0 = wy;
        if (wy > *y1) *y1 = wy;
    }
    if (*x0 < lx) *x0 = lx;
    if (*y0 < ly) *y0 = ly;
    if (*x1 > ux) *x1 = ux;
    if (*y1 > uy) *y1 = uy;
}

/* Background / effect layer. Parallax maths: a layer pixel L appears at
 * world position P = L + offset + camTL * (1 - scroll), where camTL is the
 * top-left of the (unzoomed) view around the point seen at the screen
 * centre (the camera's x, y when it looks straight on). scroll 1 = fixed
 * in the world. */
static void draw_image_layer(const pfs_layer *l)
{
    if (!l->image) return;
    float pz = l->z * PFS_LAYER_DEPTH;
    float vx0, vy0, vx1, vy1, fx, fy;
    view_rect(pz, &vx0, &vy0, &vx1, &vy1, &fx, &fy);
    float iw = (float)l->image->w, ih = (float)l->image->h;
    float tlx = fx - R.vw * 0.5f, tly = fy - R.vh * 0.5f;
    float sx = l->offset_x + tlx * (1.0f - l->scroll_x);
    float sy = l->offset_y + tly * (1.0f - l->scroll_y);

    float x0, x1, y0, y1;
    if (l->flags & PFS_REPEAT_X) { x0 = vx0; x1 = vx1; } else { x0 = sx; x1 = sx + iw; }
    if (l->flags & PFS_REPEAT_Y) { y0 = vy0; y1 = vy1; } else { y0 = sy; y1 = sy + ih; }
    if (x1 <= x0 || y1 <= y0) return;

    float rgba[4];
    layer_rgba(l, rgba);
    quad(l->image->tex, x0, y0, x1, y1, pz,
         (x0 - sx) / iw, (y0 - sy) / ih, (x1 - sx) / iw, (y1 - sy) / ih, rgba);
}

static int cmp_sprite_y(const void *a, const void *b)
{
    const pfs_sprite *p = *(pfs_sprite *const *)a, *q = *(pfs_sprite *const *)b;
    if (p->y != q->y) return p->y < q->y ? -1 : 1;
    return p < q ? -1 : p > q;   /* stable-ish tie break */
}

static void draw_sprite(const pfs_sprite *s, const float lrgba[4], float z)
{
    if (!s->visible || !s->frames || s->frame < 0 || s->frame >= s->frame_count) return;
    const pfs_frame *f = &s->frames[s->frame];
    if (!f->image) return;

    float sc = s->scale;
    float hx = s->flip_x ? (f->w - f->hot_x) : f->hot_x;
    float hy = s->flip_y ? (f->h - f->hot_y) : f->hot_y;
    float x0 = s->x - hx * sc, y0 = s->y - hy * sc;
    float x1 = x0 + f->w * sc, y1 = y0 + f->h * sc;

    float iw = (float)f->image->w, ih = (float)f->image->h;
    float u0 = f->x / iw, u1 = (f->x + f->w) / iw;
    float v0 = f->y / ih, v1 = (f->y + f->h) / ih;
    if (s->flip_x) { float t = u0; u0 = u1; u1 = t; }
    if (s->flip_y) { float t = v0; v0 = v1; v1 = t; }

    float rgba[4];
    pfs_rgb(s->tint, rgba);
    rgba[0] *= lrgba[0]; rgba[1] *= lrgba[1]; rgba[2] *= lrgba[2];
    rgba[3] = s->alpha * lrgba[3];
    quad(f->image->tex, x0, y0, x1, y1, z, u0, v0, u1, v1, rgba);
}

/* back = 1: the layer's plane is seen from behind. The quads are drawn
 * anyway (no face culling), so each sprite shows its front image mirrored;
 * the draw order within the layer is reversed so that what is in front
 * from the front is behind from the back. */
static void draw_sprite_layer(const pfs_layer *l, int back)
{
    if (!l->sprite_count) return;
    float lrgba[4];
    layer_rgba(l, lrgba);
    pfs_sprite *const *list = l->sprites;

    if (l->flags & PFS_SORT_Y) {
        if (R.ssort_cap < l->sprite_count) {
            free(R.ssort);
            R.ssort_cap = l->sprite_count * 2;
            R.ssort = malloc(sizeof *R.ssort * R.ssort_cap);
            if (!R.ssort) { R.ssort_cap = 0; return; }
        }
        memcpy(R.ssort, l->sprites, sizeof *R.ssort * l->sprite_count);
        qsort(R.ssort, l->sprite_count, sizeof *R.ssort, cmp_sprite_y);
        list = R.ssort;
    }
    int n = l->sprite_count;
    for (int i = 0; i < n; i++)
        draw_sprite(list[back ? n - 1 - i : i], lrgba, l->z * PFS_LAYER_DEPTH);
}

/* The observer: on plane z = camera z + PFS_OBSERVER_DISTANCE, facing -z
 * (towards the scene). Only ever drawn among the planes seen from behind,
 * so the texture is pre-mirrored horizontally to read the right way round
 * after a yaw spin. */
static void draw_observer(float pz)
{
    const pfs_observer *o = &G.observer;
    const pfs_image *img = o->image;
    float w = (float)img->w, h = (float)img->h;
    float x0 = o->x - (w - o->hot_x), y0 = o->y - o->hot_y;
    static const float white[4] = { 1, 1, 1, 1 };
    quad(img->tex, x0, y0, x0 + w, y0 + h, pz, 1, 0, 0, 1, white);
}

/* Image-font text queued for UI layer l this frame (NULL: the text
 * written with no layer, drawn above every UI layer). */
static void draw_font_text(const pfs_layer *l)
{
    float rgba[4] = { 1, 1, 1, 1 };
    if (l) layer_rgba(l, rgba);
    for (int i = 0; i < G.font_count; i++) {
        const pfs_font_cmd *t = &G.font_cmds[i];
        if (t->layer != l || t->font < 0) continue;
        const pfs_font *f = &G.fonts[t->font];
        float h = (float)f->height, x = t->x, y = t->y;
        const unsigned char *s = (const unsigned char *)G.font_chars + t->start;
        for (int k = 0; k < t->len; k++) {
            unsigned char ch = s[k];
            if (ch == '\n' || ch == '\r') {
                if (ch == '\r' && k + 1 < t->len && s[k + 1] == '\n') k++;
                x = t->x; y += h;
                continue;
            }
            const pfs_font_glyph *g = &f->g[ch];
            if (!g->image) continue;
            float iw = (float)g->image->w, ih = (float)g->image->h;
            quad(g->image->tex, x, y, x + g->w, y + h, 0,
                 g->x / iw, g->y / ih, (g->x + g->w) / iw, (g->y + h) / ih, rgba);
            x += g->w;
        }
    }
}

static int cmp_layer_z(const void *a, const void *b)
{
    const pfs_layer *p = *(pfs_layer *const *)a, *q = *(pfs_layer *const *)b;
    return p->z - q->z;
}

/* Collect visible layers matching the predicate, sorted by z (stable:
 * ties keep creation order thanks to the insertion-order copy + check). */
static int gather(int (*want)(const pfs_layer *))
{
    if (R.sorted_cap < G.layer_count) {
        free(R.sorted);
        R.sorted_cap = G.layer_count * 2;
        R.sorted = malloc(sizeof *R.sorted * R.sorted_cap);
        if (!R.sorted) { R.sorted_cap = 0; return 0; }
    }
    int n = 0;
    for (int i = 0; i < G.layer_count; i++)
        if (G.layers[i]->visible && want(G.layers[i])) R.sorted[n++] = G.layers[i];
    /* insertion sort: stable and n is small */
    for (int i = 1; i < n; i++) {
        pfs_layer *k = R.sorted[i];
        int j = i - 1;
        while (j >= 0 && cmp_layer_z(&R.sorted[j], &k) > 0) { R.sorted[j + 1] = R.sorted[j]; j--; }
        R.sorted[j + 1] = k;
    }
    return n;
}

static int is_world(const pfs_layer *l)  { return l->kind == PFS_LAYER_BACKGROUND || l->kind == PFS_LAYER_SPRITES; }
static int is_effect(const pfs_layer *l) { return l->kind == PFS_LAYER_EFFECT; }
static int is_scene(const pfs_layer *l)  { return is_world(l) || is_effect(l); }
static int is_ui(const pfs_layer *l)     { return l->kind == PFS_LAYER_UI; }

static void upload_lights(void)
{
    float a[PFS_MAX_LIGHTS * 4], c[PFS_MAX_LIGHTS * 4];
    int n = 0;
    for (int i = 0; i < PFS_MAX_LIGHTS; i++) {
        const pfs_light *l = &G.lights[i];
        if (!G.light_used[i] || !l->enabled) continue;
        a[n * 4 + 0] = l->x; a[n * 4 + 1] = l->y;
        a[n * 4 + 2] = l->radius; a[n * 4 + 3] = l->intensity;
        pfs_rgb(l->color, &c[n * 4]);
        c[n * 4 + 3] = 1.0f;
        n++;
    }
    glUniform3f(R.u_ambient, G.ambient[0], G.ambient[1], G.ambient[2]);
    glUniform1i(R.u_light_count, n);
    if (n) {
        glUniform4fv(R.u_light_a, n, a);
        glUniform4fv(R.u_light_c, n, c);
    }
}

/* ---------------------------------------------------------------- frame */

static void write_ppm(const char *path, int w, int h)
{
    uint8_t *px = malloc((size_t)w * h * 4);
    if (!px) return;
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px);
    FILE *f = fopen(path, "wb");
    if (f) {
        fprintf(f, "P6\n%d %d\n255\n", w, h);
        for (int y = h - 1; y >= 0; y--)          /* GL rows are bottom-up */
            for (int x = 0; x < w; x++) fwrite(px + ((size_t)y * w + x) * 4, 1, 3, f);
        fclose(f);
        fprintf(stderr, "pfs: screenshot saved to %s\n", path);
    }
    free(px);
}

void render_frame(void)
{
    float clear[3];
    pfs_rgb(G.cfg.clear_color, clear);
    for (int i = 0; i < 3; i++) {             /* the clear colour is part of the scene */
        clear[i] *= G.bright_scene;
        if (clear[i] > 1) clear[i] = 1;
    }

    glUseProgram(R.prog);
    glBindVertexArray(R.vao);
    glBindBuffer(GL_ARRAY_BUFFER, R.vbo);
    glActiveTexture(GL_TEXTURE0);
    glUniform1i(R.u_tex, 0);
    R.cur_tex = 0;

    /* 1. virtual screen */
    glBindFramebuffer(GL_FRAMEBUFFER, R.fbo);
    glViewport(0, 0, R.vw, R.vh);
    glClearColor(clear[0], clear[1], clear[2], 1);
    glClear(GL_COLOR_BUFFER_BIT);

    /* Camera (orthographic or perspective; see pfs_camera.c) */
    mat4 world = camera_matrix();

    /* 2-3. world layers (lit) then effect layers (unlit), each in z order:
     * that is the order seen from the front. A plane seen from behind
     * (camera_sees_back) is drawn in the reverse of that order, and only
     * if it is a sprite layer: sprites show their mirrored front, while
     * background and effect layers are culled so they don't hide the
     * sprites. In orthographic every plane is on the same side; in
     * perspective the two groups never overlap on screen (a view ray only
     * meets planes on one side of the eye), so drawing the front-facing
     * group first is correct. */
    upload_lights();
    int n = gather(is_scene);
    int lit = -1;
    /* The observer belongs to the back group (it faces the scene), drawn
     * where its plane falls in that group's far-to-near order. */
    float obs_z = G.camera.z + PFS_OBSERVER_DISTANCE;
    int obs_pending = G.observer.visible && G.observer.image && camera_sees_back(obs_z);
    for (int back = 0; back < 2; back++) {
        for (int k = 0; k < 2 * n; k++) {
            /* front: world layers then effects, ascending z;  back: reversed */
            int kk = back ? 2 * n - 1 - k : k;
            const pfs_layer *l = R.sorted[kk % n];
            if ((kk >= n) != (l->kind == PFS_LAYER_EFFECT)) continue;   /* wrong phase */
            if (camera_sees_back(l->z * PFS_LAYER_DEPTH) != back) continue;
            if (back && l->kind != PFS_LAYER_SPRITES) continue;          /* culled */
            if (back && obs_pending && l->z * PFS_LAYER_DEPTH <= obs_z) {
                if (lit != 0) { set_mvp(&world, 0, G.bright_scene); lit = 0; }
                draw_observer(obs_z);
                obs_pending = 0;
            }
            int want_lit = l->kind != PFS_LAYER_EFFECT;
            if (want_lit != lit) { set_mvp(&world, want_lit, G.bright_scene); lit = want_lit; }
            if (l->kind == PFS_LAYER_SPRITES) draw_sprite_layer(l, back);
            else draw_image_layer(l);
        }
    }
    if (obs_pending) {                    /* no back-facing layer nearer than it */
        if (lit != 0) set_mvp(&world, 0, G.bright_scene);
        draw_observer(obs_z);
    }

    /* 4. UI layers, screen space */
    mat4 ui = mat4_ortho(0, (float)R.vw, (float)R.vh, 0, -4096, 4096);
    set_mvp(&ui, 0, G.bright_ui);
    n = gather(is_ui);
    for (int i = 0; i < n; i++) {
        draw_sprite_layer(R.sorted[i], 0);
        draw_font_text(R.sorted[i]);
    }
    draw_font_text(NULL);                 /* text written with no layer */
    flush();

    /* 5. present to the window */
    int dw, dh;
    plat_drawable_size(&dw, &dh);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, dw, dh);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);

    /* Largest integer scale that fits (crisp pixels); fall back to a
     * fractional fit if the window is smaller than the virtual screen. */
    float sx = (float)dw / R.vw, sy = (float)dh / R.vh;
    float s = sx < sy ? sx : sy;
    if (s >= 1.0f) s = floorf(s);
    float pw = R.vw * s, ph = R.vh * s;
    float px = floorf((dw - pw) * 0.5f + G.shake_x * s);
    float py = floorf((dh - ph) * 0.5f + G.shake_y * s);

    mat4 win = mat4_ortho(0, (float)dw, (float)dh, 0, -1, 1);
    set_mvp(&win, 0, 1.0f);
    const float white[4] = { 1, 1, 1, 1 };
    /* FBO rows are bottom-up, so flip v */
    quad(R.fbo_tex, px, py, px + pw, py + ph, 0, 0, 1, 1, 0, white);

    if (G.flash_time > 0) {
        float k = G.flash_time / G.flash_dur;
        float rgba[4] = { G.flash_rgb[0], G.flash_rgb[1], G.flash_rgb[2], G.flash_strength * k };
        quad(R.white_tex, 0, 0, (float)dw, (float)dh, 0, 0, 0, 1, 1, rgba);
    }

    /* debug text: native window pixels */
    float auto_scale = floorf(dh / 540.0f);
    if (auto_scale < 1) auto_scale = 1;
    for (int i = 0; i < G.text_count; i++) {
        const pfs_text_cmd *t = &G.text_cmds[i];
        float ts = t->scale > 0 ? t->scale : auto_scale;
        float rgba[4];
        pfs_rgb(t->color, rgba);
        rgba[3] = 1;
        float shadow[4] = { 0, 0, 0, 0.75f };
        float x = t->x, y = t->y;
        for (int pass = 0; pass < 2; pass++) {
            x = t->x; y = t->y;
            for (int k = 0; k < t->len; k++) {
                unsigned char ch = (unsigned char)G.text_chars[t->start + k];
                if (ch == '\n') { x = t->x; y += 16 * ts; continue; }
                int gx, gy;
                if (text_glyph(ch, &gx, &gy)) {
                    float o = pass == 0 ? ts : 0;          /* drop shadow */
                    quad(R.font_tex, x + o, y + o, x + o + 8 * ts, y + o + 16 * ts, 0,
                         gx / (float)R.font_w, gy / (float)R.font_h,
                         (gx + 8) / (float)R.font_w, (gy + 16) / (float)R.font_h,
                         pass == 0 ? shadow : rgba);
                }
                x += 8 * ts;
            }
        }
    }
    flush();

    /* 6. screenshot + swap */
    if (G.screenshot_path[0]) {
        write_ppm(G.screenshot_path, dw, dh);
        G.screenshot_path[0] = 0;
    }
    plat_swap();
}
