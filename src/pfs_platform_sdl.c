/*
 * pfs_platform_sdl.c - the only file that talks to SDL2.
 *
 * Window creation, OpenGL 3.3 core context, event pump, keyboard and
 * gamepad input, clock. Porting to another backend means reimplementing
 * the plat_* functions declared in pfs_internal.h.
 */
/* Games define a plain main(); the engine owns SDL so no SDL2main. */
#define SDL_MAIN_HANDLED
#include <SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pfs_internal.h"

static SDL_Window        *s_window;
static SDL_GLContext      s_ctx;
static SDL_GameController *s_pad;
static Uint64             s_freq;

static void *get_proc(const char *name) { return SDL_GL_GetProcAddress(name); }

static void open_first_pad(void)
{
    for (int i = 0; i < SDL_NumJoysticks() && !s_pad; i++)
        if (SDL_IsGameController(i)) {
            s_pad = SDL_GameControllerOpen(i);
            if (s_pad) fprintf(stderr, "pfs: gamepad: %s\n", SDL_GameControllerName(s_pad));
        }
}

int plat_init(const pfs_config *cfg)
{
    SDL_SetMainReady();
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER | SDL_INIT_TIMER) != 0) {
        fprintf(stderr, "pfs: SDL_Init failed: %s\n", SDL_GetError());
        return -1;
    }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
#ifdef __APPLE__
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
#endif
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);

    int w = cfg->virtual_width * cfg->window_scale;
    int h = cfg->virtual_height * cfg->window_scale;
    s_window = SDL_CreateWindow(cfg->title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                w, h, SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE |
                                SDL_WINDOW_ALLOW_HIGHDPI);
    if (!s_window) {
        fprintf(stderr, "pfs: SDL_CreateWindow failed: %s\n", SDL_GetError());
        return -1;
    }
    s_ctx = SDL_GL_CreateContext(s_window);
    if (!s_ctx) {
        fprintf(stderr, "pfs: OpenGL 3.3 core context failed: %s\n", SDL_GetError());
        return -1;
    }
    if (pfs_gl_load(get_proc) != 0) return -1;
    SDL_GL_SetSwapInterval(cfg->vsync ? 1 : 0);
    if (cfg->fullscreen) plat_set_fullscreen(1);

    s_freq = SDL_GetPerformanceFrequency();
    open_first_pad();
    return 0;
}

void plat_shutdown(void)
{
    if (s_pad) SDL_GameControllerClose(s_pad);
    if (s_ctx) SDL_GL_DeleteContext(s_ctx);
    if (s_window) SDL_DestroyWindow(s_window);
    s_pad = NULL; s_ctx = NULL; s_window = NULL;
    SDL_Quit();
}

static int pad_btn(SDL_GameControllerButton b)
{
    return s_pad && SDL_GameControllerGetButton(s_pad, b);
}

static int pad_axis(SDL_GameControllerAxis a, int sign)
{
    if (!s_pad) return 0;
    int v = SDL_GameControllerGetAxis(s_pad, a);
    return sign < 0 ? v < -12000 : v > 12000;   /* dead zone ~37% */
}

static float pad_raw(SDL_GameControllerAxis a)
{
    if (!s_pad) return 0;
    float v = SDL_GameControllerGetAxis(s_pad, a) / 32767.0f;
    return v < -1 ? -1 : v > 1 ? 1 : v;
}

/* Round dead zone: below dz the stick reads 0; beyond, the length is
 * rescaled from dz..1 to 0..1 (direction kept) and capped at 1. */
static void pad_stick(SDL_GameControllerAxis ax, SDL_GameControllerAxis ay, float *x, float *y)
{
    float rx = pad_raw(ax), ry = pad_raw(ay), dz = G.pad_deadzone;
    float m = sqrtf(rx * rx + ry * ry);
    if (m <= dz || m == 0) { *x = *y = 0; return; }
    float k = (m - dz) / (1 - dz);
    if (k > 1) k = 1;
    *x = rx / m * k; *y = ry / m * k;
}

const char *plat_pad_name(void)
{
    if (!s_pad) return NULL;
    const char *n = SDL_GameControllerName(s_pad);
    return n ? n : "gamepad";
}

void plat_poll(void)
{
    memcpy(G.keys_prev, G.keys, sizeof G.keys);
    memcpy(G.btn_prev, G.btn, sizeof G.btn);

    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        switch (e.type) {
        case SDL_QUIT: G.running = 0; break;
        case SDL_CONTROLLERDEVICEADDED: if (!s_pad) open_first_pad(); break;
        case SDL_CONTROLLERDEVICEREMOVED:
            if (s_pad && !SDL_GameControllerGetAttached(s_pad)) {
                SDL_GameControllerClose(s_pad);
                s_pad = NULL;
                open_first_pad();
            }
            break;
        default: break;
        }
    }

    int n = 0;
    const Uint8 *ks = SDL_GetKeyboardState(&n);
    if (n > PFS_KEY_COUNT) n = PFS_KEY_COUNT;
    memcpy(G.keys, ks, (size_t)n);

#define K(sc) ks[SDL_SCANCODE_##sc]
    G.btn[PFS_BTN_UP]     = K(UP) || K(W) || pad_btn(SDL_CONTROLLER_BUTTON_DPAD_UP)    || pad_axis(SDL_CONTROLLER_AXIS_LEFTY, -1);
    G.btn[PFS_BTN_DOWN]   = K(DOWN) || K(S) || pad_btn(SDL_CONTROLLER_BUTTON_DPAD_DOWN)  || pad_axis(SDL_CONTROLLER_AXIS_LEFTY, 1);
    G.btn[PFS_BTN_LEFT]   = K(LEFT) || K(A) || pad_btn(SDL_CONTROLLER_BUTTON_DPAD_LEFT)  || pad_axis(SDL_CONTROLLER_AXIS_LEFTX, -1);
    G.btn[PFS_BTN_RIGHT]  = K(RIGHT) || K(D) || pad_btn(SDL_CONTROLLER_BUTTON_DPAD_RIGHT) || pad_axis(SDL_CONTROLLER_AXIS_LEFTX, 1);
    G.btn[PFS_BTN_A]      = K(Z) || K(J) || pad_btn(SDL_CONTROLLER_BUTTON_A);
    G.btn[PFS_BTN_B]      = K(X) || K(K) || pad_btn(SDL_CONTROLLER_BUTTON_B);
    G.btn[PFS_BTN_START]  = K(RETURN) || pad_btn(SDL_CONTROLLER_BUTTON_START);
    G.btn[PFS_BTN_SELECT] = K(TAB) || pad_btn(SDL_CONTROLLER_BUTTON_BACK);
    G.btn[PFS_BTN_X]      = K(L) || pad_btn(SDL_CONTROLLER_BUTTON_X);
    G.btn[PFS_BTN_Y]      = K(I) || pad_btn(SDL_CONTROLLER_BUTTON_Y);
    G.btn[PFS_BTN_L]      = pad_btn(SDL_CONTROLLER_BUTTON_LEFTSHOULDER);
    G.btn[PFS_BTN_R]      = pad_btn(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER);
    G.btn[PFS_BTN_L3]     = pad_btn(SDL_CONTROLLER_BUTTON_LEFTSTICK);
    G.btn[PFS_BTN_R3]     = pad_btn(SDL_CONTROLLER_BUTTON_RIGHTSTICK);
#undef K

    pad_stick(SDL_CONTROLLER_AXIS_LEFTX, SDL_CONTROLLER_AXIS_LEFTY,
              &G.axes[PFS_AXIS_LEFT_X], &G.axes[PFS_AXIS_LEFT_Y]);
    pad_stick(SDL_CONTROLLER_AXIS_RIGHTX, SDL_CONTROLLER_AXIS_RIGHTY,
              &G.axes[PFS_AXIS_RIGHT_X], &G.axes[PFS_AXIS_RIGHT_Y]);
    float lt = pad_raw(SDL_CONTROLLER_AXIS_TRIGGERLEFT), rt = pad_raw(SDL_CONTROLLER_AXIS_TRIGGERRIGHT);
    G.axes[PFS_AXIS_L2] = lt > 0 ? lt : 0;
    G.axes[PFS_AXIS_R2] = rt > 0 ? rt : 0;
    G.btn[PFS_BTN_L2] = G.axes[PFS_AXIS_L2] >= 0.5f;   /* triggers count as pressed */
    G.btn[PFS_BTN_R2] = G.axes[PFS_AXIS_R2] >= 0.5f;   /* past half way             */
}

void plat_swap(void) { SDL_GL_SwapWindow(s_window); }

void plat_drawable_size(int *w, int *h) { SDL_GL_GetDrawableSize(s_window, w, h); }

/* Borderless "desktop" full screen: no video mode change. SDL remembers
 * the windowed size and position and restores them on the way back. */
int plat_set_fullscreen(int on)
{
    if (!s_window) return -1;
    if (SDL_SetWindowFullscreen(s_window, on ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0) != 0) {
        fprintf(stderr, "pfs: full screen %s failed: %s\n", on ? "on" : "off", SDL_GetError());
        return -1;
    }
    SDL_ShowCursor(on ? SDL_DISABLE : SDL_ENABLE);
    return 0;
}

int plat_fullscreen(void)
{
    return s_window && (SDL_GetWindowFlags(s_window) & SDL_WINDOW_FULLSCREEN) != 0;
}

double plat_time(void) { return (double)SDL_GetPerformanceCounter() / (double)s_freq; }

void *plat_read_file(const char *path, size_t *size)
{
    SDL_RWops *rw = SDL_RWFromFile(path, "rb");
    if (!rw) {
        fprintf(stderr, "pfs: cannot open %s: %s\n", path, SDL_GetError());
        return NULL;
    }
    Sint64 n = SDL_RWsize(rw);
    void *buf = n >= 0 ? malloc((size_t)n + 1) : NULL;
    if (buf && SDL_RWread(rw, buf, 1, (size_t)n) != (size_t)n) { free(buf); buf = NULL; }
    SDL_RWclose(rw);
    if (!buf) { fprintf(stderr, "pfs: failed reading %s\n", path); return NULL; }
    ((char *)buf)[n] = 0;   /* handy for text files */
    *size = (size_t)n;
    return buf;
}

const char *plat_base_path(void)
{
    static char *base;
    if (!base) {
        base = SDL_GetBasePath();
        if (!base) base = SDL_strdup("");
    }
    return base;
}

void plat_sleep(double seconds)
{
    if (seconds <= 0) return;
    /* SDL_Delay is ms-granular and may oversleep; sleep most of it and
     * spin briefly for the remainder for a steadier frame rate. */
    double end = plat_time() + seconds;
    if (seconds > 0.002) SDL_Delay((Uint32)((seconds - 0.002) * 1000.0));
    while (plat_time() < end) { /* spin */ }
}
