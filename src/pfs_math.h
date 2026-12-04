/* pfs_math.h - tiny column-major 4x4 matrix helpers (OpenGL layout). */
#ifndef PFS_MATH_H
#define PFS_MATH_H

#include <math.h>
#include <string.h>

typedef struct { float m[16]; } mat4;

static inline mat4 mat4_identity(void)
{
    mat4 r; memset(&r, 0, sizeof r);
    r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1.0f;
    return r;
}

static inline mat4 mat4_mul(mat4 a, mat4 b)
{
    mat4 r;
    for (int c = 0; c < 4; c++)
        for (int row = 0; row < 4; row++) {
            float s = 0;
            for (int k = 0; k < 4; k++) s += a.m[k * 4 + row] * b.m[c * 4 + k];
            r.m[c * 4 + row] = s;
        }
    return r;
}

/* glOrtho equivalent. Pass bottom > top for a y-down screen. */
static inline mat4 mat4_ortho(float l, float r, float b, float t, float n, float f)
{
    mat4 o = mat4_identity();
    o.m[0]  = 2.0f / (r - l);
    o.m[5]  = 2.0f / (t - b);
    o.m[10] = -2.0f / (f - n);
    o.m[12] = -(r + l) / (r - l);
    o.m[13] = -(t + b) / (t - b);
    o.m[14] = -(f + n) / (f - n);
    return o;
}

static inline mat4 mat4_translate(float x, float y, float z)
{
    mat4 o = mat4_identity();
    o.m[12] = x; o.m[13] = y; o.m[14] = z;
    return o;
}

static inline mat4 mat4_scale(float x, float y, float z)
{
    mat4 o = mat4_identity();
    o.m[0] = x; o.m[5] = y; o.m[10] = z;
    return o;
}

static inline mat4 mat4_rot_z(float a)
{
    mat4 o = mat4_identity();
    float c = cosf(a), s = sinf(a);
    o.m[0] = c;  o.m[1] = s;
    o.m[4] = -s; o.m[5] = c;
    return o;
}

static inline mat4 mat4_rot_x(float a)
{
    mat4 o = mat4_identity();
    float c = cosf(a), s = sinf(a);
    o.m[5] = c;  o.m[6] = s;
    o.m[9] = -s; o.m[10] = c;
    return o;
}

static inline mat4 mat4_rot_y(float a)
{
    mat4 o = mat4_identity();
    float c = cosf(a), s = sinf(a);
    o.m[0] = c;  o.m[2] = -s;
    o.m[8] = s;  o.m[10] = c;
    return o;
}

#endif
