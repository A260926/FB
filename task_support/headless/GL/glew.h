#ifndef CRAFT_HEADLESS_GL_H
#define CRAFT_HEADLESS_GL_H
/* Window/device boundary only; no visibility, topology or meshing implementation. */
typedef unsigned int GLuint;
typedef unsigned int GLenum;
typedef int GLsizei;
typedef float GLfloat;
#define GL_FALSE 0
#define glUseProgram(...) ((void)0)
#define glUniformMatrix4fv(...) ((void)0)
#define glUniform3f(...) ((void)0)
#define glUniform1i(...) ((void)0)
#define glUniform1f(...) ((void)0)
#endif
