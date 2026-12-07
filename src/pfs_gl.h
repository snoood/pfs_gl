/*
 * pfs_gl.h - minimal, self-contained OpenGL 3.3 core loader.
 *
 * We deliberately do not depend on system GL headers (GL/gl.h, glcorearb.h)
 * because they vary per platform and are often missing from minimal
 * installs. Instead we declare only the types, constants and functions the
 * engine uses, and resolve function pointers at runtime through the
 * platform layer (SDL_GL_GetProcAddress). To use a new GL function, add it
 * to PFS_GL_FUNCS below (and any constants it needs).
 */
#ifndef PFS_GL_H
#define PFS_GL_H

#include <stddef.h>

/* GL entry points use the stdcall convention on Windows (matters on 32-bit). */
#if defined(_WIN32)
#define PFS_APIENTRY __stdcall
#else
#define PFS_APIENTRY
#endif

typedef unsigned int  GLenum;
typedef unsigned int  GLuint;
typedef int           GLint;
typedef int           GLsizei;
typedef float         GLfloat;
typedef unsigned char GLboolean;
typedef char          GLchar;
typedef unsigned int  GLbitfield;
typedef unsigned char GLubyte;
typedef ptrdiff_t     GLsizeiptr;
typedef ptrdiff_t     GLintptr;

#define GL_FALSE                  0
#define GL_TRUE                   1
#define GL_NO_ERROR               0
#define GL_ZERO                   0
#define GL_ONE                    1
#define GL_TRIANGLES              0x0004
#define GL_DEPTH_BUFFER_BIT       0x0100
#define GL_COLOR_BUFFER_BIT       0x4000
#define GL_SRC_ALPHA              0x0302
#define GL_ONE_MINUS_SRC_ALPHA    0x0303
#define GL_CULL_FACE              0x0B44
#define GL_DEPTH_TEST             0x0B71
#define GL_BLEND                  0x0BE2
#define GL_SCISSOR_TEST           0x0C11
#define GL_UNPACK_ALIGNMENT       0x0CF5
#define GL_PACK_ALIGNMENT         0x0D05
#define GL_UNPACK_ROW_LENGTH      0x0CF2
#define GL_TEXTURE_2D             0x0DE1
#define GL_UNSIGNED_BYTE          0x1401
#define GL_UNSIGNED_SHORT         0x1403
#define GL_FLOAT                  0x1406
#define GL_RGBA                   0x1908
#define GL_VENDOR                 0x1F00
#define GL_RENDERER               0x1F01
#define GL_VERSION                0x1F02
#define GL_NEAREST                0x2600
#define GL_LINEAR                 0x2601
#define GL_TEXTURE_MAG_FILTER     0x2800
#define GL_TEXTURE_MIN_FILTER     0x2801
#define GL_TEXTURE_WRAP_S         0x2802
#define GL_TEXTURE_WRAP_T         0x2803
#define GL_REPEAT                 0x2901
#define GL_RGBA8                  0x8058
#define GL_CLAMP_TO_EDGE          0x812F
#define GL_TEXTURE0               0x84C0
#define GL_ARRAY_BUFFER           0x8892
#define GL_ELEMENT_ARRAY_BUFFER   0x8893
#define GL_STREAM_DRAW            0x88E0
#define GL_STATIC_DRAW            0x88E4
#define GL_DYNAMIC_DRAW           0x88E8
#define GL_FRAGMENT_SHADER        0x8B30
#define GL_VERTEX_SHADER          0x8B31
#define GL_COMPILE_STATUS         0x8B81
#define GL_LINK_STATUS            0x8B82
#define GL_INFO_LOG_LENGTH        0x8B84
#define GL_SHADING_LANGUAGE_VERSION 0x8B8C
#define GL_READ_FRAMEBUFFER       0x8CA8
#define GL_DRAW_FRAMEBUFFER       0x8CA9
#define GL_FRAMEBUFFER_COMPLETE   0x8CD5
#define GL_COLOR_ATTACHMENT0      0x8CE0
#define GL_FRAMEBUFFER            0x8D40

/* X-macro: return type, name, parameter list */
#define PFS_GL_FUNCS(X) \
    X(void,   glClear,            (GLbitfield mask)) \
    X(void,   glClearColor,       (GLfloat r, GLfloat g, GLfloat b, GLfloat a)) \
    X(void,   glViewport,         (GLint x, GLint y, GLsizei w, GLsizei h)) \
    X(void,   glScissor,          (GLint x, GLint y, GLsizei w, GLsizei h)) \
    X(void,   glEnable,           (GLenum cap)) \
    X(void,   glDisable,          (GLenum cap)) \
    X(void,   glBlendFunc,        (GLenum s, GLenum d)) \
    X(GLenum, glGetError,         (void)) \
    X(const GLubyte *, glGetString, (GLenum name)) \
    X(void,   glPixelStorei,      (GLenum p, GLint v)) \
    X(void,   glReadPixels,       (GLint x, GLint y, GLsizei w, GLsizei h, GLenum f, GLenum t, void *data)) \
    X(void,   glGenTextures,      (GLsizei n, GLuint *t)) \
    X(void,   glDeleteTextures,   (GLsizei n, const GLuint *t)) \
    X(void,   glBindTexture,      (GLenum target, GLuint t)) \
    X(void,   glActiveTexture,    (GLenum unit)) \
    X(void,   glTexParameteri,    (GLenum target, GLenum p, GLint v)) \
    X(void,   glTexImage2D,       (GLenum target, GLint level, GLint ifmt, GLsizei w, GLsizei h, GLint border, GLenum fmt, GLenum type, const void *px)) \
    X(void,   glTexSubImage2D,    (GLenum target, GLint level, GLint x, GLint y, GLsizei w, GLsizei h, GLenum fmt, GLenum type, const void *px)) \
    X(void,   glGetTexImage,      (GLenum target, GLint level, GLenum fmt, GLenum type, void *px)) \
    X(GLuint, glCreateShader,     (GLenum type)) \
    X(void,   glShaderSource,     (GLuint s, GLsizei n, const GLchar *const *src, const GLint *len)) \
    X(void,   glCompileShader,    (GLuint s)) \
    X(void,   glGetShaderiv,      (GLuint s, GLenum p, GLint *v)) \
    X(void,   glGetShaderInfoLog, (GLuint s, GLsizei max, GLsizei *len, GLchar *log)) \
    X(void,   glDeleteShader,     (GLuint s)) \
    X(GLuint, glCreateProgram,    (void)) \
    X(void,   glAttachShader,     (GLuint p, GLuint s)) \
    X(void,   glBindAttribLocation, (GLuint p, GLuint i, const GLchar *name)) \
    X(void,   glLinkProgram,      (GLuint p)) \
    X(void,   glGetProgramiv,     (GLuint p, GLenum e, GLint *v)) \
    X(void,   glGetProgramInfoLog,(GLuint p, GLsizei max, GLsizei *len, GLchar *log)) \
    X(void,   glDeleteProgram,    (GLuint p)) \
    X(void,   glUseProgram,       (GLuint p)) \
    X(GLint,  glGetUniformLocation, (GLuint p, const GLchar *name)) \
    X(void,   glUniform1i,        (GLint loc, GLint v)) \
    X(void,   glUniform1f,        (GLint loc, GLfloat v)) \
    X(void,   glUniform3f,        (GLint loc, GLfloat a, GLfloat b, GLfloat c)) \
    X(void,   glUniform4fv,       (GLint loc, GLsizei n, const GLfloat *v)) \
    X(void,   glUniformMatrix4fv, (GLint loc, GLsizei n, GLboolean t, const GLfloat *v)) \
    X(void,   glGenVertexArrays,  (GLsizei n, GLuint *a)) \
    X(void,   glBindVertexArray,  (GLuint a)) \
    X(void,   glDeleteVertexArrays, (GLsizei n, const GLuint *a)) \
    X(void,   glGenBuffers,       (GLsizei n, GLuint *b)) \
    X(void,   glBindBuffer,       (GLenum target, GLuint b)) \
    X(void,   glBufferData,       (GLenum target, GLsizeiptr size, const void *data, GLenum usage)) \
    X(void,   glBufferSubData,    (GLenum target, GLintptr off, GLsizeiptr size, const void *data)) \
    X(void,   glDeleteBuffers,    (GLsizei n, const GLuint *b)) \
    X(void,   glVertexAttribPointer, (GLuint i, GLint size, GLenum type, GLboolean norm, GLsizei stride, const void *ptr)) \
    X(void,   glEnableVertexAttribArray, (GLuint i)) \
    X(void,   glDrawArrays,       (GLenum mode, GLint first, GLsizei count)) \
    X(void,   glGenFramebuffers,  (GLsizei n, GLuint *f)) \
    X(void,   glBindFramebuffer,  (GLenum target, GLuint f)) \
    X(void,   glFramebufferTexture2D, (GLenum target, GLenum att, GLenum textarget, GLuint tex, GLint level)) \
    X(GLenum, glCheckFramebufferStatus, (GLenum target)) \
    X(void,   glDeleteFramebuffers, (GLsizei n, const GLuint *f))

/* Function pointers are named pfsgl_<name>; macros map the normal GL names. */
#define PFS_GL_DECLARE(ret, name, args) \
    typedef ret (PFS_APIENTRY *PFNPFS_##name) args; \
    extern PFNPFS_##name pfsgl_##name;
PFS_GL_FUNCS(PFS_GL_DECLARE)
#undef PFS_GL_DECLARE

#define glClear pfsgl_glClear
#define glClearColor pfsgl_glClearColor
#define glViewport pfsgl_glViewport
#define glScissor pfsgl_glScissor
#define glEnable pfsgl_glEnable
#define glDisable pfsgl_glDisable
#define glBlendFunc pfsgl_glBlendFunc
#define glGetError pfsgl_glGetError
#define glGetString pfsgl_glGetString
#define glPixelStorei pfsgl_glPixelStorei
#define glReadPixels pfsgl_glReadPixels
#define glGenTextures pfsgl_glGenTextures
#define glDeleteTextures pfsgl_glDeleteTextures
#define glBindTexture pfsgl_glBindTexture
#define glActiveTexture pfsgl_glActiveTexture
#define glTexParameteri pfsgl_glTexParameteri
#define glTexImage2D pfsgl_glTexImage2D
#define glTexSubImage2D pfsgl_glTexSubImage2D
#define glGetTexImage pfsgl_glGetTexImage
#define glCreateShader pfsgl_glCreateShader
#define glShaderSource pfsgl_glShaderSource
#define glCompileShader pfsgl_glCompileShader
#define glGetShaderiv pfsgl_glGetShaderiv
#define glGetShaderInfoLog pfsgl_glGetShaderInfoLog
#define glDeleteShader pfsgl_glDeleteShader
#define glCreateProgram pfsgl_glCreateProgram
#define glAttachShader pfsgl_glAttachShader
#define glBindAttribLocation pfsgl_glBindAttribLocation
#define glLinkProgram pfsgl_glLinkProgram
#define glGetProgramiv pfsgl_glGetProgramiv
#define glGetProgramInfoLog pfsgl_glGetProgramInfoLog
#define glDeleteProgram pfsgl_glDeleteProgram
#define glUseProgram pfsgl_glUseProgram
#define glGetUniformLocation pfsgl_glGetUniformLocation
#define glUniform1i pfsgl_glUniform1i
#define glUniform1f pfsgl_glUniform1f
#define glUniform3f pfsgl_glUniform3f
#define glUniform4fv pfsgl_glUniform4fv
#define glUniformMatrix4fv pfsgl_glUniformMatrix4fv
#define glGenVertexArrays pfsgl_glGenVertexArrays
#define glBindVertexArray pfsgl_glBindVertexArray
#define glDeleteVertexArrays pfsgl_glDeleteVertexArrays
#define glGenBuffers pfsgl_glGenBuffers
#define glBindBuffer pfsgl_glBindBuffer
#define glBufferData pfsgl_glBufferData
#define glBufferSubData pfsgl_glBufferSubData
#define glDeleteBuffers pfsgl_glDeleteBuffers
#define glVertexAttribPointer pfsgl_glVertexAttribPointer
#define glEnableVertexAttribArray pfsgl_glEnableVertexAttribArray
#define glDrawArrays pfsgl_glDrawArrays
#define glGenFramebuffers pfsgl_glGenFramebuffers
#define glBindFramebuffer pfsgl_glBindFramebuffer
#define glFramebufferTexture2D pfsgl_glFramebufferTexture2D
#define glCheckFramebufferStatus pfsgl_glCheckFramebufferStatus
#define glDeleteFramebuffers pfsgl_glDeleteFramebuffers

/* Resolve every function via the supplied lookup. Returns 0 on success,
 * otherwise the number of functions that could not be found. */
int pfs_gl_load(void *(*get_proc)(const char *name));

#endif
