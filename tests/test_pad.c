/* test_pad.c - gamepad input, end to end: plugs in an SDL virtual game
 * controller, sets its buttons and axes, and checks what the engine
 * reports through pfs_button_*, pfs_pad_axis and pfs_pad_*. */
/* Plain main(), like the engine: without this SDL.h renames main to
 * SDL_main and MSVC finds no entry point (LNK2019). */
#define SDL_MAIN_HANDLED
#include <SDL.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "pfs/pfs.h"

static int failures;
#define CHECK(cond, ...) do { if (!(cond)) { failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); \
    printf(__VA_ARGS__); printf("\n"); } else { printf("ok   "); printf(__VA_ARGS__); printf("\n"); } } while (0)
#define NEAR(a, b) (fabsf((a) - (b)) < 0.01f)

static SDL_Joystick *joy;
static int stage;

static void axis(SDL_GameControllerAxis a, float v)
{
    SDL_JoystickSetVirtualAxis(joy, a, (Sint16)(v < 0 ? v * 32768 : v * 32767));
}
/* A virtual device's trigger axis spans the whole joystick range, which
 * SDL maps to 0..1 (rest = -1), so trigger value v is raw 2v - 1. */
static void trigger(SDL_GameControllerAxis a, float v) { axis(a, 2 * v - 1); }
static void button(SDL_GameControllerButton b, int down) { SDL_JoystickSetVirtualButton(joy, b, (Uint8)down); }

static int init(void *u)
{
    (void)u;
    CHECK(!pfs_pad_connected() && pfs_pad_name()[0] == 0, "no gamepad at start");
    CHECK(pfs_pad_axis(PFS_AXIS_LEFT_X) == 0 && pfs_pad_axis(PFS_AXIS_R2) == 0, "axes read 0 with no gamepad");
    CHECK(NEAR(pfs_pad_deadzone(), 0.2f), "dead zone defaults to 0.2");
    pfs_pad_set_deadzone(5);
    CHECK(NEAR(pfs_pad_deadzone(), 0.9f), "dead zone clamps to 0.9");
    pfs_pad_set_deadzone(0.2f);
    CHECK(pfs_pad_axis((pfs_axis)99) == 0 && !pfs_button_down((pfs_button)99) && !pfs_button_down((pfs_button)-1),
          "out-of-range axis/button read 0");

    SDL_VirtualJoystickDesc d;
    SDL_zero(d);
    d.version = SDL_VIRTUAL_JOYSTICK_DESC_VERSION;
    d.type = SDL_JOYSTICK_TYPE_GAMECONTROLLER;
    d.naxes = SDL_CONTROLLER_AXIS_MAX;
    d.nbuttons = SDL_CONTROLLER_BUTTON_MAX;
    d.name = "pfs virtual pad";
    int idx = SDL_JoystickAttachVirtualEx(&d);
    if (idx < 0) { printf("SKIP: no virtual joystick support: %s\n", SDL_GetError()); return 0; }
    joy = SDL_JoystickOpen(idx);
    CHECK(joy != NULL, "virtual pad attached");
    trigger(SDL_CONTROLLER_AXIS_TRIGGERLEFT, 0);     /* triggers at rest */
    trigger(SDL_CONTROLLER_AXIS_TRIGGERRIGHT, 0);
    return 0;
}

static void update(void *u, float dt)
{
    (void)u; (void)dt;
    if (!joy) { pfs_quit(); return; }
    switch (stage++) {
    case 0: break;                                   /* engine sees the device-added event */
    case 1:
        CHECK(pfs_pad_connected(), "engine picked up the pad");
        CHECK(pfs_pad_axis(PFS_AXIS_L2) == 0 && !pfs_button_down(PFS_BTN_R2), "triggers at rest read 0");
        CHECK(!strcmp(pfs_pad_name(), "pfs virtual pad"), "pad name (%s)", pfs_pad_name());
        button(SDL_CONTROLLER_BUTTON_X, 1); button(SDL_CONTROLLER_BUTTON_Y, 1);
        button(SDL_CONTROLLER_BUTTON_LEFTSHOULDER, 1); button(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, 1);
        button(SDL_CONTROLLER_BUTTON_LEFTSTICK, 1); button(SDL_CONTROLLER_BUTTON_RIGHTSTICK, 1);
        axis(SDL_CONTROLLER_AXIS_LEFTX, 1.0f);       /* full right */
        axis(SDL_CONTROLLER_AXIS_RIGHTX, -0.6f); axis(SDL_CONTROLLER_AXIS_RIGHTY, 0.8f);  /* length 1 */
        trigger(SDL_CONTROLLER_AXIS_TRIGGERLEFT, 0.25f); trigger(SDL_CONTROLLER_AXIS_TRIGGERRIGHT, 0.75f);
        break;
    case 2:
        CHECK(pfs_button_pressed(PFS_BTN_X) && pfs_button_pressed(PFS_BTN_Y), "X and Y pressed");
        CHECK(pfs_button_pressed(PFS_BTN_L) && pfs_button_pressed(PFS_BTN_R), "shoulders pressed");
        CHECK(pfs_button_pressed(PFS_BTN_L3) && pfs_button_pressed(PFS_BTN_R3), "stick clicks pressed");
        CHECK(!pfs_button_down(PFS_BTN_L2) && pfs_button_pressed(PFS_BTN_R2),
              "trigger counts as a button past half way (LT 0.25 no, RT 0.75 yes)");
        CHECK(!pfs_button_down(PFS_BTN_A) && !pfs_button_down(PFS_BTN_START), "other buttons untouched");
        CHECK(NEAR(pfs_pad_axis(PFS_AXIS_LEFT_X), 1) && NEAR(pfs_pad_axis(PFS_AXIS_LEFT_Y), 0),
              "left stick full right reads 1, 0 (%.3f, %.3f)", pfs_pad_axis(PFS_AXIS_LEFT_X), pfs_pad_axis(PFS_AXIS_LEFT_Y));
        CHECK(pfs_button_down(PFS_BTN_RIGHT), "left stick still works as the d-pad");
        CHECK(NEAR(pfs_pad_axis(PFS_AXIS_RIGHT_X), -0.6f) && NEAR(pfs_pad_axis(PFS_AXIS_RIGHT_Y), 0.8f),
              "right stick at full tilt keeps its direction (%.3f, %.3f)",
              pfs_pad_axis(PFS_AXIS_RIGHT_X), pfs_pad_axis(PFS_AXIS_RIGHT_Y));
        CHECK(NEAR(pfs_pad_axis(PFS_AXIS_L2), 0.25f) && NEAR(pfs_pad_axis(PFS_AXIS_R2), 0.75f),
              "triggers read 0..1 (%.3f, %.3f)", pfs_pad_axis(PFS_AXIS_L2), pfs_pad_axis(PFS_AXIS_R2));
        axis(SDL_CONTROLLER_AXIS_LEFTX, 0.15f);      /* inside the 0.2 dead zone */
        axis(SDL_CONTROLLER_AXIS_RIGHTX, 0); axis(SDL_CONTROLLER_AXIS_RIGHTY, -0.6f);  /* half way out */
        break;
    case 3:
        CHECK(pfs_button_down(PFS_BTN_X) && !pfs_button_pressed(PFS_BTN_X), "held button is down, not pressed again");
        CHECK(pfs_pad_axis(PFS_AXIS_LEFT_X) == 0, "inside the dead zone reads 0");
        CHECK(NEAR(pfs_pad_axis(PFS_AXIS_RIGHT_Y), -0.5f) && pfs_pad_axis(PFS_AXIS_RIGHT_X) == 0,
              "0.6 tilt rescales to 0.5 past a 0.2 dead zone (%.3f)", pfs_pad_axis(PFS_AXIS_RIGHT_Y));
        pfs_pad_set_deadzone(0);
        break;
    case 4:
        CHECK(NEAR(pfs_pad_axis(PFS_AXIS_LEFT_X), 0.15f), "dead zone 0 passes small tilts (%.3f)",
              pfs_pad_axis(PFS_AXIS_LEFT_X));
        SDL_JoystickClose(joy);
        SDL_JoystickDetachVirtual(0);
        break;
    case 5: break;
    case 6:
        CHECK(!pfs_pad_connected() && pfs_pad_axis(PFS_AXIS_R2) == 0 && !pfs_button_down(PFS_BTN_X),
              "unplugging clears the pad");
        pfs_quit();
        break;
    }
}

int main(void)
{
    pfs_config cfg = pfs_default_config();
    cfg.title = "pfs pad test";
    cfg.window_scale = 1;
    pfs_callbacks cb = { init, update, NULL };
    CHECK(pfs_run(&cfg, &cb, NULL) == 0, "pfs_run returned 0");
    printf("%s (%d failure%s)\n", failures ? "FAILED" : "PASSED", failures, failures == 1 ? "" : "s");
    return failures ? 1 : 0;
}
