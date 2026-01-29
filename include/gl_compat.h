#ifndef GL_COMPAT_H
#define GL_COMPAT_H

// Prefer FreeGLUT when available (common on Kali/Ubuntu). Fall back to classic GLUT.

#if defined(__has_include)
#  if __has_include(<GL/freeglut.h>)
#    include <GL/freeglut.h>
#  elif __has_include(<GL/glut.h>)
#    include <GL/glut.h>
#  else
#    error "Neither <GL/freeglut.h> nor <GL/glut.h> found. Install freeglut3-dev."
#  endif
#else
#  include <GL/freeglut.h>
#endif

#endif
