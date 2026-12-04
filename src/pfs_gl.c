#include "pfs_gl.h"
#include <stdio.h>

#define PFS_GL_DEFINE(ret, name, args) PFNPFS_##name pfsgl_##name = NULL;
PFS_GL_FUNCS(PFS_GL_DEFINE)
#undef PFS_GL_DEFINE

int pfs_gl_load(void *(*get_proc)(const char *name))
{
    int missing = 0;
#define PFS_GL_RESOLVE(ret, name, args)                                   \
    pfsgl_##name = (PFNPFS_##name)get_proc(#name);                        \
    if (!pfsgl_##name) {                                                  \
        fprintf(stderr, "pfs: missing GL function %s\n", #name);          \
        missing++;                                                        \
    }
    PFS_GL_FUNCS(PFS_GL_RESOLVE)
#undef PFS_GL_RESOLVE
    return missing;
}
