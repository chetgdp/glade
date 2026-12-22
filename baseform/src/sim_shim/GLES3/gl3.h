// sim_shim/GLES3/gl3.h
// Native build shim for view_check.c: player_rig.c is compiled unchanged, its two GL calls only need to link.
#ifndef SIM_SHIM_GL3_H
#define SIM_SHIM_GL3_H
typedef unsigned int GLuint;
#define GL_INVALID_INDEX 0xFFFFFFFFu
static inline GLuint glGetUniformBlockIndex(GLuint program, const char *name) { (void)program; (void)name; return GL_INVALID_INDEX; }
static inline void glUniformBlockBinding(GLuint program, GLuint index, GLuint binding) { (void)program; (void)index; (void)binding; }
#endif
