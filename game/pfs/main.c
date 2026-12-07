/*
 * main.c - game entry point.
 */
#include <stdio.h>
#include "main.h"
#include "game_pack.h"     /* the assets, compiled in (see CMakeLists.txt) */

/* Called once when the window and GL exist: load assets, build the scene.
 * Return non-zero to abort. */
static int game_init(void *user)
{
    game *g = user;
    g->pack = pfs_pack_load_memory(game_pack, game_pack_size);
    if (!g->pack) return -1;

    return 0;
}

/* Called every frame with a fixed timestep. */
static void game_update(void *user, float dt)
{
    game *g = user;
    (void)g;
    (void)dt;

    if (pfs_key_pressed(PFS_KEY_ESCAPE)) pfs_quit();
}

/* Called once before the engine shuts down (assets still valid). */
static void game_shutdown(void *user)
{
    (void)user;
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    static game g;
    pfs_config cfg = pfs_default_config();
    cfg.title = GAME_TITLE;

    pfs_callbacks cb = { game_init, game_update, game_shutdown };
    return pfs_run(&cfg, &cb, &g);
}
