#ifndef HPL_GLES_COMPAT_H
#define HPL_GLES_COMPAT_H

#include <GLES3/gl3.h>
#include <GLES2/gl2ext.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef double GLdouble;

#define GLEE_LINK_FAIL     0
#define GLEE_LINK_PARTIAL  1
#define GLEE_LINK_COMPLETE 2

#define GLEE_VERSION_1_2                GL_TRUE
#define GLEE_VERSION_1_3                GL_TRUE
#define GLEE_VERSION_1_4                GL_TRUE
#define GLEE_VERSION_1_5                GL_TRUE
#define GLEE_VERSION_2_0                GL_TRUE
#define GLEE_VERSION_2_1                GL_TRUE
#define GLEE_ARB_multitexture           GL_TRUE
#define GLEE_ARB_vertex_buffer_object   GL_TRUE
#define GLEE_ARB_texture_cube_map       GL_TRUE
#define GLEE_ARB_texture_env_combine    GL_TRUE
#define GLEE_ARB_texture_env_dot3       GL_TRUE
#define GLEE_ARB_texture_env_add        GL_TRUE
#define GLEE_ARB_texture_border_clamp   GL_TRUE
#define GLEE_ARB_texture_mirrored_repeat GL_TRUE
#define GLEE_ARB_texture_rectangle      GL_TRUE
#define GLEE_ARB_multisample            GL_FALSE
#define GLEE_ARB_occlusion_query        GL_FALSE
#define GLEE_ARB_texture_compression    GL_FALSE
#define GLEE_ARB_fragment_program       GL_FALSE
#define GLEE_ARB_vertex_program         GL_FALSE
#define GLEE_EXT_blend_func_separate    GL_TRUE
#define GLEE_EXT_stencil_wrap           GL_TRUE
#define GLEE_EXT_stencil_two_side       GL_FALSE
#define GLEE_EXT_texture_filter_anisotropic GL_FALSE
#define GLEE_ATI_separate_stencil       GL_TRUE
#define GLEE_ATI_fragment_shader        GL_FALSE
#define GLEE_NV_register_combiners      GL_FALSE
#define GLEE_SGIS_generate_mipmap       GL_TRUE

GLboolean GLeeInit(void);

#ifndef GL_QUADS
#define GL_QUADS 0x0007
#endif
#ifndef GL_QUAD_STRIP
#define GL_QUAD_STRIP 0x0008
#endif
#ifndef GL_POLYGON
#define GL_POLYGON 0x0009
#endif

#ifndef GL_TEXTURE_1D
#define GL_TEXTURE_1D 0x0DE0
#endif
#ifndef GL_TEXTURE_RECTANGLE_ARB
#define GL_TEXTURE_RECTANGLE_ARB 0x84F5
#endif
#ifndef GL_TEXTURE_CUBE_MAP_ARB
#define GL_TEXTURE_CUBE_MAP_ARB GL_TEXTURE_CUBE_MAP
#endif
#ifndef GL_TEXTURE_CUBE_MAP_POSITIVE_X_ARB
#define GL_TEXTURE_CUBE_MAP_POSITIVE_X_ARB GL_TEXTURE_CUBE_MAP_POSITIVE_X
#endif

#ifndef GL_CLAMP
#define GL_CLAMP 0x2900
#endif
#ifndef GL_CLAMP_TO_BORDER
#define GL_CLAMP_TO_BORDER 0x812D
#endif

#ifndef GL_BGR
#define GL_BGR 0x80E0
#endif
#ifndef GL_BGR_EXT
#define GL_BGR_EXT 0x80E0
#endif
#ifndef GL_BGRA
#define GL_BGRA 0x80E1
#endif
#ifndef GL_BGRA_EXT
#define GL_BGRA_EXT 0x80E1
#endif

#ifndef GL_MODELVIEW
#define GL_MODELVIEW 0x1700
#endif
#ifndef GL_PROJECTION
#define GL_PROJECTION 0x1701
#endif
#ifndef GL_MODELVIEW_MATRIX
#define GL_MODELVIEW_MATRIX 0x0BA6
#endif
#ifndef GL_PROJECTION_MATRIX
#define GL_PROJECTION_MATRIX 0x0BA7
#endif
#ifndef GL_TEXTURE_MATRIX
#define GL_TEXTURE_MATRIX 0x0BA8
#endif
#ifndef GL_MODELVIEW_PROJECTION_MATRIX
#define GL_MODELVIEW_PROJECTION_MATRIX 0x0BA9
#endif

#ifndef GL_VERTEX_ARRAY
#define GL_VERTEX_ARRAY 0x8074
#endif
#ifndef GL_NORMAL_ARRAY
#define GL_NORMAL_ARRAY 0x8075
#endif
#ifndef GL_COLOR_ARRAY
#define GL_COLOR_ARRAY 0x8076
#endif
#ifndef GL_INDEX_ARRAY
#define GL_INDEX_ARRAY 0x8077
#endif
#ifndef GL_TEXTURE_COORD_ARRAY
#define GL_TEXTURE_COORD_ARRAY 0x8078
#endif
#ifndef GL_EDGE_FLAG_ARRAY
#define GL_EDGE_FLAG_ARRAY 0x8079
#endif

#ifndef GL_ALPHA_TEST
#define GL_ALPHA_TEST 0x0BC0
#endif
#ifndef GL_CLIP_PLANE0
#define GL_CLIP_PLANE0 0x3000
#endif
#ifndef GL_FOG
#define GL_FOG 0x0B60
#endif
#ifndef GL_MULTISAMPLE_ARB
#define GL_MULTISAMPLE_ARB 0x809D
#endif
#ifndef GL_STENCIL_TEST_TWO_SIDE_EXT
#define GL_STENCIL_TEST_TWO_SIDE_EXT 0x8910
#endif
#ifndef GL_PERSPECTIVE_CORRECTION_HINT
#define GL_PERSPECTIVE_CORRECTION_HINT 0x0C50
#endif
#ifndef GL_SMOOTH
#define GL_SMOOTH 0x1D01
#endif
#ifndef GL_ALL_ATTRIB_BITS
#define GL_ALL_ATTRIB_BITS 0xFFFFFFFFu
#endif

#ifndef GL_TEXTURE_ENV
#define GL_TEXTURE_ENV 0x2300
#endif
#ifndef GL_TEXTURE_ENV_MODE
#define GL_TEXTURE_ENV_MODE 0x2200
#endif
#ifndef GL_TEXTURE_ENV_COLOR
#define GL_TEXTURE_ENV_COLOR 0x2201
#endif
#ifndef GL_MODULATE
#define GL_MODULATE 0x2100
#endif
#ifndef GL_ADD
#define GL_ADD 0x0104
#endif
#ifndef GL_COMBINE_ARB
#define GL_COMBINE_ARB 0x8570
#endif
#ifndef GL_COMBINE_RGB_ARB
#define GL_COMBINE_RGB_ARB 0x8571
#endif
#ifndef GL_COMBINE_ALPHA_ARB
#define GL_COMBINE_ALPHA_ARB 0x8572
#endif
#ifndef GL_RGB_SCALE_ARB
#define GL_RGB_SCALE_ARB 0x8573
#endif
#ifndef GL_ALPHA_SCALE
#define GL_ALPHA_SCALE 0x0D1C
#endif
#ifndef GL_ADD_SIGNED_ARB
#define GL_ADD_SIGNED_ARB 0x8574
#endif
#ifndef GL_INTERPOLATE_ARB
#define GL_INTERPOLATE_ARB 0x8575
#endif
#ifndef GL_SUBTRACT_ARB
#define GL_SUBTRACT_ARB 0x84E7
#endif
#ifndef GL_CONSTANT_ARB
#define GL_CONSTANT_ARB 0x8576
#endif
#ifndef GL_PRIMARY_COLOR_ARB
#define GL_PRIMARY_COLOR_ARB 0x8577
#endif
#ifndef GL_PREVIOUS_ARB
#define GL_PREVIOUS_ARB 0x8578
#endif
#ifndef GL_SOURCE0_RGB_ARB
#define GL_SOURCE0_RGB_ARB 0x8580
#endif
#ifndef GL_SOURCE1_RGB_ARB
#define GL_SOURCE1_RGB_ARB 0x8581
#endif
#ifndef GL_SOURCE2_RGB_ARB
#define GL_SOURCE2_RGB_ARB 0x8582
#endif
#ifndef GL_SOURCE0_ALPHA_ARB
#define GL_SOURCE0_ALPHA_ARB 0x8588
#endif
#ifndef GL_SOURCE1_ALPHA_ARB
#define GL_SOURCE1_ALPHA_ARB 0x8589
#endif
#ifndef GL_SOURCE2_ALPHA_ARB
#define GL_SOURCE2_ALPHA_ARB 0x858A
#endif
#ifndef GL_OPERAND0_RGB_ARB
#define GL_OPERAND0_RGB_ARB 0x8590
#endif
#ifndef GL_OPERAND1_RGB_ARB
#define GL_OPERAND1_RGB_ARB 0x8591
#endif
#ifndef GL_OPERAND2_RGB_ARB
#define GL_OPERAND2_RGB_ARB 0x8592
#endif
#ifndef GL_OPERAND0_ALPHA_ARB
#define GL_OPERAND0_ALPHA_ARB 0x8598
#endif
#ifndef GL_OPERAND1_ALPHA_ARB
#define GL_OPERAND1_ALPHA_ARB 0x8599
#endif
#ifndef GL_OPERAND2_ALPHA_ARB
#define GL_OPERAND2_ALPHA_ARB 0x859A
#endif
#ifndef GL_DOT3_RGB_ARB
#define GL_DOT3_RGB_ARB 0x86AE
#endif
#ifndef GL_DOT3_RGBA_ARB
#define GL_DOT3_RGBA_ARB 0x86AF
#endif

#ifndef GL_TEXTURE0_ARB
#define GL_TEXTURE0_ARB GL_TEXTURE0
#define GL_TEXTURE1_ARB GL_TEXTURE1
#define GL_TEXTURE2_ARB GL_TEXTURE2
#define GL_TEXTURE3_ARB GL_TEXTURE3
#define GL_TEXTURE4_ARB GL_TEXTURE4
#endif

#ifndef GL_ARRAY_BUFFER_ARB
#define GL_ARRAY_BUFFER_ARB GL_ARRAY_BUFFER
#define GL_ELEMENT_ARRAY_BUFFER_ARB GL_ELEMENT_ARRAY_BUFFER
#define GL_STATIC_DRAW_ARB GL_STATIC_DRAW
#define GL_DYNAMIC_DRAW_ARB GL_DYNAMIC_DRAW
#define GL_STREAM_DRAW_ARB GL_STREAM_DRAW
#endif

#ifndef GL_INCR_WRAP_EXT
#define GL_INCR_WRAP_EXT GL_INCR_WRAP
#define GL_DECR_WRAP_EXT GL_DECR_WRAP
#endif

#ifndef GL_MAX_TEXTURE_COORDS_ARB
#define GL_MAX_TEXTURE_COORDS_ARB 0x8871
#endif
#ifndef GL_MAX_TEXTURE_IMAGE_UNITS_ARB
#define GL_MAX_TEXTURE_IMAGE_UNITS_ARB GL_MAX_TEXTURE_IMAGE_UNITS
#endif
#ifndef GL_MAX_GENERAL_COMBINERS_NV
#define GL_MAX_GENERAL_COMBINERS_NV 0x854D
#endif
#ifndef GL_TEXTURE_MAX_ANISOTROPY_EXT
#define GL_TEXTURE_MAX_ANISOTROPY_EXT 0x84FE
#endif
#ifndef GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT
#define GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT 0x84FF
#endif

#ifndef GL_SAMPLER_1D
#define GL_SAMPLER_1D 0x8B5D
#endif
#ifndef GL_SAMPLER_2D_RECT
#define GL_SAMPLER_2D_RECT 0x8B63
#endif

#ifndef GL_SAMPLES_PASSED_ARB
#define GL_SAMPLES_PASSED_ARB 0x8914
#define GL_QUERY_RESULT_ARB 0x8866
#define GL_QUERY_RESULT_AVAILABLE_ARB 0x8867
#endif

#ifndef GL_FRAGMENT_SHADER_ATI
#define GL_FRAGMENT_SHADER_ATI 0x8920
#define GL_REG_0_ATI 0x8921
#define GL_REG_1_ATI 0x8922
#define GL_REG_2_ATI 0x8923
#define GL_CON_0_ATI 0x8941
#define GL_SWIZZLE_STR_ATI 0x8976
#define GL_SWIZZLE_STR_DR_ATI 0x8978
#define GL_MUL_ATI 0x8964
#define GL_DOT3_ATI 0x8966
#define GL_2X_BIT_ATI 0x00000001
#define GL_BIAS_BIT_ATI 0x00000008
#endif

#define glGenBuffersARB         glGenBuffers
#define glDeleteBuffersARB      glDeleteBuffers
#define glBindBufferARB         glBindBuffer
#define glBufferDataARB         glBufferData
#define glBlendFuncSeparateEXT  glBlendFuncSeparate
#define glStencilOpSeparateATI  glStencilOpSeparate
void glStencilFuncSeparateATI(GLenum frontfunc, GLenum backfunc, GLint ref, GLuint mask);

void hplGlesShutdown(void);
void hplGlesResetState(void);

void glMatrixMode(GLenum mode);
void glLoadIdentity(void);
void glLoadMatrixf(const GLfloat* m);
void glPushMatrix(void);
void glPopMatrix(void);
void glOrtho(GLdouble left, GLdouble right, GLdouble bottom, GLdouble top, GLdouble zNear, GLdouble zFar);
void glTranslatef(GLfloat x, GLfloat y, GLfloat z);
void glRotatef(GLfloat angle, GLfloat x, GLfloat y, GLfloat z);
void glScalef(GLfloat x, GLfloat y, GLfloat z);

void glEnableClientState(GLenum array);
void glDisableClientState(GLenum array);
void glClientActiveTexture(GLenum texture);
void glVertexPointer(GLint size, GLenum type, GLsizei stride, const void* pointer);
void glNormalPointer(GLenum type, GLsizei stride, const void* pointer);
void glColorPointer(GLint size, GLenum type, GLsizei stride, const void* pointer);
void glTexCoordPointer(GLint size, GLenum type, GLsizei stride, const void* pointer);
void glColor4f(GLfloat r, GLfloat g, GLfloat b, GLfloat a);

void glBegin(GLenum mode);
void glEnd(void);
void glVertex2f(GLfloat x, GLfloat y);
void glVertex3f(GLfloat x, GLfloat y, GLfloat z);
void glTexCoord2f(GLfloat s, GLfloat t);
void glTexCoord3f(GLfloat s, GLfloat t, GLfloat r);
void glMultiTexCoord3f(GLenum target, GLfloat s, GLfloat t, GLfloat r);

void glAlphaFunc(GLenum func, GLclampf ref);
void glClipPlane(GLenum plane, const GLdouble* equation);
void glTexEnvi(GLenum target, GLenum pname, GLint param);
void glTexEnvfv(GLenum target, GLenum pname, const GLfloat* params);
void glShadeModel(GLenum mode);
void glPushAttrib(GLbitfield mask);
void glPopAttrib(void);
void glClearDepth(GLdouble depth);
void glDrawBuffer(GLenum mode);
void glActiveStencilFaceEXT(GLenum face);

void glTexImage1D(GLenum target, GLint level, GLint internalformat, GLsizei width,
                  GLint border, GLenum format, GLenum type, const void* pixels);
GLint gluBuild1DMipmaps(GLenum target, GLint internalFormat, GLsizei width,
                        GLenum format, GLenum type, const void* data);
GLint gluBuild2DMipmaps(GLenum target, GLint internalFormat, GLsizei width, GLsizei height,
                        GLenum format, GLenum type, const void* data);

void glGenQueriesARB(GLsizei n, GLuint* ids);
void glDeleteQueriesARB(GLsizei n, const GLuint* ids);
void glBeginQueryARB(GLenum target, GLuint id);
void glEndQueryARB(GLenum target);
void glGetQueryObjectivARB(GLuint id, GLenum pname, GLint* params);

GLuint glGenFragmentShadersATI(GLuint range);
void glDeleteFragmentShaderATI(GLuint id);
void glBindFragmentShaderATI(GLuint id);
void glBeginFragmentShaderATI(void);
void glEndFragmentShaderATI(void);
void glSampleMapATI(GLuint dst, GLuint interp, GLenum swizzle);
void glSetFragmentShaderConstantATI(GLuint dst, const GLfloat* value);
void glColorFragmentOp2ATI(GLenum op, GLuint dst, GLuint dstMask, GLuint dstMod,
                           GLuint arg1, GLuint arg1Rep, GLuint arg1Mod,
                           GLuint arg2, GLuint arg2Rep, GLuint arg2Mod);
void glAlphaFragmentOp2ATI(GLenum op, GLuint dst, GLuint dstMod,
                           GLuint arg1, GLuint arg1Rep, GLuint arg1Mod,
                           GLuint arg2, GLuint arg2Rep, GLuint arg2Mod);

void hplGlesEnable(GLenum cap);
void hplGlesDisable(GLenum cap);
void hplGlesActiveTexture(GLenum texture);
void hplGlesBindTexture(GLenum target, GLuint texture);
void hplGlesDeleteTextures(GLsizei n, const GLuint* textures);
void hplGlesTexImage2D(GLenum target, GLint level, GLint internalformat,
                       GLsizei width, GLsizei height, GLint border,
                       GLenum format, GLenum type, const void* pixels);
void hplGlesTexSubImage2D(GLenum target, GLint level, GLint xoffset, GLint yoffset,
                          GLsizei width, GLsizei height, GLenum format, GLenum type,
                          const void* pixels);
void hplGlesCopyTexImage2D(GLenum target, GLint level, GLenum internalformat,
                           GLint x, GLint y, GLsizei width, GLsizei height, GLint border);
void hplGlesCopyTexSubImage2D(GLenum target, GLint level, GLint xoffset, GLint yoffset,
                              GLint x, GLint y, GLsizei width, GLsizei height);
void hplGlesTexParameteri(GLenum target, GLenum pname, GLint param);
void hplGlesTexParameterf(GLenum target, GLenum pname, GLfloat param);
void hplGlesGetFloatv(GLenum pname, GLfloat* params);
void hplGlesGetIntegerv(GLenum pname, GLint* params);
void hplGlesHint(GLenum target, GLenum mode);
void hplGlesShaderSource(GLuint shader, GLsizei count, const GLchar* const* string, const GLint* length);
void hplGlesLinkProgram(GLuint program);
void hplGlesUseProgram(GLuint program);
void hplGlesDrawElements(GLenum mode, GLsizei count, GLenum type, const void* indices);
void hplGlesViewport(GLint x, GLint y, GLsizei width, GLsizei height);
GLuint hplGlesGetDefaultFragmentShader(void);

#ifdef __cplusplus
}
#endif

#ifndef HPL_GLES_IMPLEMENTATION
#define glEnable            hplGlesEnable
#define glDisable           hplGlesDisable
#define glActiveTexture     hplGlesActiveTexture
#define glBindTexture       hplGlesBindTexture
#define glDeleteTextures    hplGlesDeleteTextures
#define glTexImage2D        hplGlesTexImage2D
#define glTexSubImage2D     hplGlesTexSubImage2D
#define glCopyTexImage2D    hplGlesCopyTexImage2D
#define glCopyTexSubImage2D hplGlesCopyTexSubImage2D
#define glTexParameteri     hplGlesTexParameteri
#define glTexParameterf     hplGlesTexParameterf
#define glGetFloatv         hplGlesGetFloatv
#define glGetIntegerv       hplGlesGetIntegerv
#define glHint              hplGlesHint
#define glShaderSource      hplGlesShaderSource
#define glLinkProgram       hplGlesLinkProgram
#define glUseProgram        hplGlesUseProgram
#define glDrawElements      hplGlesDrawElements
#define glViewport          hplGlesViewport
#endif

#endif