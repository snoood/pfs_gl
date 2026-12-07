/* pfs_camera.c - the camera: view and projection matrices, look-at,
 * reset, projection toggle and world -> screen projection.
 *
 * view = Rz(roll) * Rx(pitch) * Ry(yaw) * T(-eye)   (eye space looks down
 * -z, with y pointing down the screen). The projection is orthographic or
 * perspective; zoom is applied in the projection, so a perspective zoom
 * narrows the lens rather than moving the camera. */
#include "pfs_internal.h"

static mat4 camera_rotation(const pfs_camera *c)
{
    return mat4_mul(mat4_rot_z(c->roll), mat4_mul(mat4_rot_x(c->pitch), mat4_rot_y(c->yaw)));
}

/* Eye position, snapped to the pixel grid at the current zoom so pixel
 * art does not shimmer while scrolling. */
static void camera_eye(const pfs_camera *c, float e[3])
{
    e[0] = floorf(c->x * c->zoom + 0.5f) / c->zoom;
    e[1] = floorf(c->y * c->zoom + 0.5f) / c->zoom;
    e[2] = c->z;
}

/* Perspective focal length in virtual pixels (at zoom 1): the distance at
 * which one world unit covers one virtual pixel. The default (fov 0) makes
 * that PFS_CAMERA_Z, matching the orthographic view of the z = 0 plane. */
static float camera_focal(const pfs_camera *c)
{
    if (c->fov > 0.01f && c->fov < 3.1f)
        return G.cfg.virtual_height * 0.5f / tanf(c->fov * 0.5f);
    return PFS_CAMERA_Z;
}

static int is_persp(const pfs_camera *c) { return c->projection == PFS_PERSPECTIVE; }

mat4 camera_matrix(void)
{
    const pfs_camera *c = &G.camera;
    float e[3];
    camera_eye(c, e);
    mat4 view = mat4_mul(camera_rotation(c), mat4_translate(-e[0], -e[1], -e[2]));
    float hw = G.cfg.virtual_width * 0.5f, hh = G.cfg.virtual_height * 0.5f;
    mat4 proj;
    if (is_persp(c)) {
        /* x_ndc = zoom*f*x/(hw * -z), y flipped for a y-down screen. No
         * depth buffer, so near/far only clip: near 1, far 1e6. */
        float f = camera_focal(c) * c->zoom, n = 1.0f, fa = 1e6f;
        memset(&proj, 0, sizeof proj);
        proj.m[0] = f / hw;
        proj.m[5] = -f / hh;
        proj.m[10] = -(fa + n) / (fa - n);
        proj.m[11] = -1.0f;
        proj.m[14] = -2.0f * fa * n / (fa - n);
    } else {
        /* Depth range just wide enough never to clip the scene. */
        proj = mat4_mul(mat4_ortho(-hw, hw, hh, -hh, -1e6f, 1e6f),
                        mat4_scale(c->zoom, c->zoom, 1.0f));
    }
    return mat4_mul(proj, view);
}

int camera_plane_point(float sx, float sy, float pz, float *wx, float *wy)
{
    const pfs_camera *c = &G.camera;
    mat4 r = camera_rotation(c);
    float e[3];
    camera_eye(c, e);
    /* Eye-space vectors back to world: multiply by R transposed. Column i
     * of R^T is row i of R, i.e. r.m[k*4 + i] for k = 0..2.
     * Ortho: rays are parallel, start offset sideways by (u, v).
     * Perspective: rays start at the eye and fan out through (u, v, -f). */
    float u = sx / c->zoom, v = sy / c->zoom, off[3], dir[3];
    float f = is_persp(c) ? camera_focal(c) : 0.0f;
    for (int i = 0; i < 3; i++) {
        float side = r.m[i * 4 + 0] * u + r.m[i * 4 + 1] * v;
        float fwd = -r.m[i * 4 + 2];
        if (f > 0) { off[i] = 0; dir[i] = side + fwd * f; }
        else       { off[i] = side; dir[i] = fwd; }
    }
    if (fabsf(dir[2]) < 1e-4f * (f > 0 ? f : 1.0f)) return 0;
    float t = (pz - e[2] - off[2]) / dir[2];
    if (f > 0 && t <= 0) return 0;        /* plane is behind this ray */
    *wx = e[0] + off[0] + t * dir[0];
    *wy = e[1] + off[1] + t * dir[1];
    return 1;
}

int camera_sees_back(float pz)
{
    const pfs_camera *c = &G.camera;
    if (is_persp(c)) return c->z < pz;    /* the eye is on the plane's back side */
    /* Orthographic: every plane is seen from the same side, decided by the
     * view direction's z (world view direction = R^T (0,0,-1), whose z is
     * -R[2][2]); it points towards +z when looking at the backs. */
    mat4 r = camera_rotation(c);
    return -r.m[10] > 0;
}

pfs_camera *pfs_camera_get(void) { return &G.camera; }

void pfs_camera_reset_view(void)
{
    G.camera.pitch = G.camera.yaw = G.camera.roll = 0;
    G.camera.z = PFS_CAMERA_Z;
}

pfs_projection pfs_camera_toggle_projection(void)
{
    G.camera.projection = is_persp(&G.camera) ? PFS_ORTHOGRAPHIC : PFS_PERSPECTIVE;
    return G.camera.projection;
}

int pfs_camera_look_at(float x, float y, float z)
{
    pfs_camera *c = &G.camera;
    float fx = x - c->x, fy = y - c->y, fz = z - c->z;
    if (fx * fx + fy * fy + fz * fz < 1e-12f) return -1;
    /* Ry(yaw) must bring f into the y-z plane facing -z, then Rx(pitch)
     * must line it up with -z. Works for both projections: the target
     * ends up on the view axis through the eye. */
    float h = sqrtf(fx * fx + fz * fz);
    c->yaw = atan2f(fx, -fz);
    c->pitch = atan2f(-fy, h);
    return 0;
}

int pfs_camera_project(float x, float y, float z, float *screen_x, float *screen_y)
{
    mat4 m = camera_matrix();
    float cx = m.m[0] * x + m.m[4] * y + m.m[8] * z + m.m[12];
    float cy = m.m[1] * x + m.m[5] * y + m.m[9] * z + m.m[13];
    float cw = m.m[3] * x + m.m[7] * y + m.m[11] * z + m.m[15];
    if (cw <= 1e-6f) return -1;
    /* clip -> NDC -> virtual pixels (NDC y is up, the screen is y-down) */
    if (screen_x) *screen_x = (cx / cw + 1.0f) * 0.5f * G.cfg.virtual_width;
    if (screen_y) *screen_y = (1.0f - cy / cw) * 0.5f * G.cfg.virtual_height;
    return 0;
}
