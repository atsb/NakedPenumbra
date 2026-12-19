/*
 * Copyright (C) 2006-2010 - Frictional Games
 *
 * This file is part of HPL1 Engine and is distributed under the GNU GPL v3
 * or (at your option) any later version.
 */
#include "Implementation/GLSLProgram.h"
#include "Implementation/SDLTexture.h"
#include "Graphics/Texture.h"
#include "System/LowLevelSystem.h"
#include "Math/Math.h"
#include <fstream>
#include <sstream>
#include <cstring>
#include <cstdlib>
#include <vector>
#include <cmath>

#ifndef GL_SAMPLER_2D_RECT
#define GL_SAMPLER_2D_RECT 0x8B63
#endif

namespace hpl {

cGLSLProgram* cGLSLProgram::spCurrentVertex = NULL;
cGLSLProgram* cGLSLProgram::spCurrentFragment = NULL;
GLuint cGLSLProgram::slActiveProgram = 0;
GLuint cGLSLProgram::slDefaultVertexShader = 0;
GLuint cGLSLProgram::slDefaultFragmentShader = 0;
std::map<unsigned long long, GLuint> cGLSLProgram::smLinkedPrograms;
std::vector<GLuint> cGLSLProgram::smShadersToDelete;

cGLSLProgram::sUniformValue::sUniformValue()
{
    type = eUniformValue_Float;
    std::memset(values, 0, sizeof(values));
    texture = NULL;
    unit = 0;
    matrixType = eGpuProgramMatrix_ViewProjection;
    matrixOp = eGpuProgramMatrixOp_Identity;
}

cGLSLProgram::cGLSLProgram(tString asName, eGpuProgramType aType)
    : iGpuProgram(asName, aType), msName(asName), mShader(0)
{
}

cGLSLProgram::~cGLSLProgram()
{
    /* Shader objects are retained until ShutdownGLSL(): cached linked pairs may
       still refer to them and can be selected again by other materials. */
    Unload();
}

bool cGLSLProgram::Reload()
{
    if (msFile.empty()) return false;
    return CreateFromFile(msFile, msEntry);
}

void cGLSLProgram::Unload()
{
    if (mShader != 0)
    {
        bool removedCurrentStage = false;
        if (spCurrentVertex == this)
        {
            spCurrentVertex = NULL;
            removedCurrentStage = true;
        }
        if (spCurrentFragment == this)
        {
            spCurrentFragment = NULL;
            removedCurrentStage = true;
        }
        /* See destructor: defer shader deletion until cached programs are gone.
           If this stage was current, update the GL binding to match the surviving
           stage instead of leaving a stale linked program active. */
        mShader = 0;
        if (removedCurrentStage)
        {
            if (spCurrentVertex || spCurrentFragment)
                ActivateCurrentPair();
            else
            {
                glUseProgram(0);
                slActiveProgram = 0;
            }
        }
    }
}

void cGLSLProgram::Destroy()
{
    Unload();
}

std::string cGLSLProgram::LoadSource(const tString& asFile) const
{
    if (asFile.empty()) return std::string();
    std::ifstream file(asFile.c_str(), std::ios::in | std::ios::binary);
    if (!file.good()) return std::string();
    std::ostringstream contents;
    contents << file.rdbuf();
    return contents.str();
}

std::string cGLSLProgram::GetFallbackSource() const
{
    /*
     * Generic GLSL 1.20 fallback. All migrated HPL vertex shaders expose the
     * same compact semantic interface, which lets this fallback pair with a
     * translated stage whose corresponding Cg asset was not supplied.
     */
    if (mProgramType == eGpuProgramType_Vertex)
    {
        return
            "#version 120\n"
            "varying vec4 hplTexCoord0; varying vec4 hplTexCoord1; "
            "varying vec4 hplTexCoord2; varying vec4 hplTexCoord3; "
            "varying vec4 hplColor0; varying vec4 hplTex0; varying vec4 hplTex1;\n"
            "uniform mat4 worldViewProj;\n"
            "void main(){ vec4 p=gl_Vertex; gl_Position=gl_ModelViewProjectionMatrix*p; "
            "hplTexCoord0=gl_MultiTexCoord0; hplTexCoord1=gl_MultiTexCoord1; "
            "hplTexCoord2=gl_MultiTexCoord2; hplTexCoord3=gl_MultiTexCoord3; "
            "hplColor0=gl_Color; hplTex0=gl_MultiTexCoord0; hplTex1=gl_MultiTexCoord1; "
            "gl_FrontColor=hplColor0; gl_TexCoord[0]=hplTexCoord0; "
            "gl_TexCoord[1]=hplTexCoord1; gl_TexCoord[2]=hplTexCoord2; "
            "gl_TexCoord[3]=hplTexCoord3; }\n";
    }
    return
        "#version 120\n"
        "uniform sampler2D tex0; uniform sampler2D tex1; uniform sampler2D tex2; "
        "uniform sampler2D tex3; uniform sampler2D tex4; uniform sampler2D tex5; "
        "uniform sampler2D tex6; uniform sampler2D tex7;\n"
        "varying vec4 hplTexCoord0; varying vec4 hplColor0;\n"
        "void main(){ gl_FragColor=texture2D(tex0,hplTexCoord0.xy)*hplColor0; }\n";
}

GLuint cGLSLProgram::CompileStage(const std::string& source) const
{
    const GLenum stage = (mProgramType == eGpuProgramType_Vertex) ? GL_VERTEX_SHADER : GL_FRAGMENT_SHADER;
    GLuint shader = glCreateShader(stage);
    if (shader == 0)
    {
        Log("GLSL: glCreateShader failed for '%s' (OpenGL 2.0 shader support required).\n", msName.c_str());
        return 0;
    }

    const GLchar* sourceText = reinterpret_cast<const GLchar*>(source.c_str());
    const GLint sourceLength = (GLint)source.size();
    glShaderSource(shader, 1, &sourceText, &sourceLength);
    glCompileShader(shader);

    GLint compiled = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
    if (compiled != GL_TRUE)
    {
        ReportShaderLog(shader, msName.c_str());
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

void cGLSLProgram::ReportShaderLog(GLuint shader, const char* label)
{
    GLint length = 0;
    glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &length);
    if (length > 1)
    {
        std::vector<GLchar> buffer((size_t)length + 1, 0);
        GLsizei written = 0;
        glGetShaderInfoLog(shader, length, &written, &buffer[0]);
        Log("GLSL compile log for '%s':\n%s\n", label ? label : "<unnamed>", &buffer[0]);
    }
}

void cGLSLProgram::ReportProgramLog(GLuint program, const char* label)
{
    GLint length = 0;
    glGetProgramiv(program, GL_INFO_LOG_LENGTH, &length);
    if (length > 1)
    {
        std::vector<GLchar> buffer((size_t)length + 1, 0);
        GLsizei written = 0;
        glGetProgramInfoLog(program, length, &written, &buffer[0]);
        Log("GLSL link log for '%s':\n%s\n", label ? label : "<program>", &buffer[0]);
    }
}

bool cGLSLProgram::CreateFromFile(const tString& asFile, const tString& asEntry)
{
    (void)asEntry; // GLSL entry points are required to be named main.
    std::string source = LoadSource(asFile);
    if (source.empty())
    {
        Log("GLSL: failed to read shader source for '%s' from '%s'.\n", msName.c_str(), asFile.c_str());
        return false;
    }

    if (mShader != 0)
    {
        if (spCurrentVertex == this) spCurrentVertex = NULL;
        if (spCurrentFragment == this) spCurrentFragment = NULL;
        /* Preserve the old object for any linked pair still in the cache. */
        mShader = 0;
    }

    mShader = CompileStage(source);
    if (mShader == 0) return false;
    smShadersToDelete.push_back(mShader);
    msFile = asFile;
    msEntry = asEntry;
    return true;
}

GLuint cGLSLProgram::CompileBuiltinStage(GLenum stage, const char* source)
{
    GLuint shader = glCreateShader(stage);
    if (!shader) return 0;
    const GLchar* text = reinterpret_cast<const GLchar*>(source);
    glShaderSource(shader, 1, &text, NULL);
    glCompileShader(shader);
    GLint compiled = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
    if (compiled != GL_TRUE)
    {
        ReportShaderLog(shader, "built-in GLSL stage");
        glDeleteShader(shader);
        return 0;
    }
    smShadersToDelete.push_back(shader);
    return shader;
}

GLuint cGLSLProgram::GetDefaultVertexShader()
{
    if (!slDefaultVertexShader)
    {
        const char* source =
            "#version 120\n"
            "varying vec4 hplTexCoord0; varying vec4 hplTexCoord1; "
            "varying vec4 hplTexCoord2; varying vec4 hplTexCoord3; "
            "varying vec4 hplColor0; varying vec4 hplTex0; varying vec4 hplTex1;\n"
            "void main(){ vec4 p=gl_Vertex; gl_Position=gl_ModelViewProjectionMatrix*p; "
            "hplTexCoord0=gl_MultiTexCoord0; hplTexCoord1=gl_MultiTexCoord1; "
            "hplTexCoord2=gl_MultiTexCoord2; hplTexCoord3=gl_MultiTexCoord3; "
            "hplColor0=gl_Color; hplTex0=gl_MultiTexCoord0; hplTex1=gl_MultiTexCoord1; "
            "gl_FrontColor=hplColor0; gl_TexCoord[0]=hplTexCoord0; "
            "gl_TexCoord[1]=hplTexCoord1; gl_TexCoord[2]=hplTexCoord2; "
            "gl_TexCoord[3]=hplTexCoord3; }\n";
        slDefaultVertexShader = CompileBuiltinStage(GL_VERTEX_SHADER, source);
    }
    return slDefaultVertexShader;
}

GLuint cGLSLProgram::GetDefaultFragmentShader()
{
    if (!slDefaultFragmentShader)
    {
        const char* source =
            "#version 120\n"
            "uniform sampler2D tex0; uniform sampler2D tex1; uniform sampler2D tex2; "
            "uniform sampler2D tex3; uniform sampler2D tex4; uniform sampler2D tex5; "
            "uniform sampler2D tex6; uniform sampler2D tex7;\n"
            "varying vec4 hplTexCoord0; varying vec4 hplColor0;\n"
            "void main(){ gl_FragColor=texture2D(tex0,hplTexCoord0.xy)*hplColor0; }\n";
        slDefaultFragmentShader = CompileBuiltinStage(GL_FRAGMENT_SHADER, source);
    }
    return slDefaultFragmentShader;
}

GLuint cGLSLProgram::GetLinkedProgram(GLuint vertexShader, GLuint fragmentShader)
{
    /* A zero shader handle is intentional here. HPL1 has many passes that use
       a GLSL vertex shader with the legacy fixed-function fragment pipeline
       (texture combiners/DOT3), particularly the Low and Medium quality light
       paths. Substituting our generic texture fragment shader changes those
       passes' maths and causes dark/overbright output. OpenGL compatibility
       contexts permit a vertex-only program; the absent stage stays fixed-function. */
    if (vertexShader == 0 && fragmentShader == 0) return 0;
    const unsigned long long key = ((unsigned long long)vertexShader << 32) | (unsigned long long)fragmentShader;
    std::map<unsigned long long, GLuint>::iterator found = smLinkedPrograms.find(key);
    if (found != smLinkedPrograms.end()) return found->second;

    GLuint program = glCreateProgram();
    if (!program) return 0;
    if (vertexShader) glAttachShader(program, vertexShader);
    if (fragmentShader) glAttachShader(program, fragmentShader);
    glLinkProgram(program);
    GLint linked = GL_FALSE;
    glGetProgramiv(program, GL_LINK_STATUS, &linked);
    if (linked != GL_TRUE)
    {
        ReportProgramLog(program, (vertexShader && fragmentShader) ?
                         "active vertex/fragment pair" : "single-stage compatibility program");
        glDeleteProgram(program);
        return 0;
    }
    smLinkedPrograms[key] = program;
    return program;
}

void cGLSLProgram::ActivateCurrentPair()
{
    const bool hasVertex = spCurrentVertex && spCurrentVertex->mShader;
    const bool hasFragment = spCurrentFragment && spCurrentFragment->mShader;

    /* Both custom stages: normal programmable rendering. A custom fragment
       without a custom vertex still needs the compatibility vertex adapter,
       because HPL's translated fragments consume hplColor0/hplTexCoordN. A
       vertex-only stage must NOT receive the generic fragment shader; it must
       flow through the fixed-function fragment pipeline just like Cg did. */
    GLuint vertexShader = 0;
    GLuint fragmentShader = 0;
    if (hasVertex && hasFragment)
    {
        vertexShader = spCurrentVertex->mShader;
        fragmentShader = spCurrentFragment->mShader;
    }
    else if (hasVertex)
    {
        vertexShader = spCurrentVertex->mShader;
#if defined(__ANDROID__) || defined(HPL_USE_GLES)
        fragmentShader = hplGlesGetDefaultFragmentShader();
#else
        fragmentShader = 0;
#endif
    }
    else if (hasFragment)
    {
        vertexShader = GetDefaultVertexShader();
        fragmentShader = spCurrentFragment->mShader;
    }
    else
    {
        glUseProgram(0);
        slActiveProgram = 0;
        return;
    }

    GLuint program = GetLinkedProgram(vertexShader, fragmentShader);
    if (!program)
    {
        glUseProgram(0);
        slActiveProgram = 0;
        return;
    }

    glUseProgram(program);
    slActiveProgram = program;
    if (spCurrentVertex) spCurrentVertex->ApplyUniforms(program);
    if (spCurrentFragment) spCurrentFragment->ApplyUniforms(program);
    if (spCurrentVertex) spCurrentVertex->ApplyTextureUnits(program);
    if (spCurrentFragment) spCurrentFragment->ApplyTextureUnits(program);
}

void cGLSLProgram::Bind()
{
    if (mProgramType == eGpuProgramType_Vertex) spCurrentVertex = this;
    else spCurrentFragment = this;
    ActivateCurrentPair();
}

void cGLSLProgram::UnBind()
{
    /* HPL calls UnBind while changing individual stages and, in a few legacy
       paths, may ask an already-stale stage object to unbind. Never let an
       unrelated object's UnBind tear down the currently active linked pair.
       The old implementation always called glUseProgram(0), even when this
       object was not part of the current pair; that silently disabled GLSL
       lighting/refraction until some later state transition rebound it. */
    bool removedCurrentStage = false;
    if (mProgramType == eGpuProgramType_Vertex && spCurrentVertex == this)
    {
        spCurrentVertex = NULL;
        removedCurrentStage = true;
    }
    if (mProgramType == eGpuProgramType_Fragment && spCurrentFragment == this)
    {
        spCurrentFragment = NULL;
        removedCurrentStage = true;
    }

    if (!removedCurrentStage)
    {
        /* Keep one diagnostic for the runtime log. This call used to disable
           whatever program happened to be active, so seeing it confirms that
           the renderer frequently reaches this legacy stale-state path. */
        static bool sbLoggedStaleUnbind = false;
        if (!sbLoggedStaleUnbind)
        {
            Log("GLSL: ignored UnBind for non-active stage '%s'; preserved active program.\n", msName.c_str());
            sbLoggedStaleUnbind = true;
        }
        return;
    }

    if (spCurrentVertex || spCurrentFragment)
    {
        /* Keep the remaining stage active with the built-in compatibility
           counterpart. Bind() will replace that counterpart when the next
           explicit stage is installed. */
        ActivateCurrentPair();
    }
    else
    {
        glUseProgram(0);
        slActiveProgram = 0;
    }
}

bool cGLSLProgram::StoreValue(const tString& asName, const sUniformValue& value)
{
    mUniforms[asName] = value;
    if (slActiveProgram != 0 &&
        ((mProgramType == eGpuProgramType_Vertex && spCurrentVertex == this) ||
         (mProgramType == eGpuProgramType_Fragment && spCurrentFragment == this)))
    {
        ApplyValue(slActiveProgram, asName, value);
    }
    return true;
}

bool cGLSLProgram::SetFloat(const tString& name, float x)
{
    sUniformValue value; value.type = eUniformValue_Float; value.values[0] = x;
    return StoreValue(name, value);
}

bool cGLSLProgram::SetVec2f(const tString& name, float x, float y)
{
    sUniformValue value; value.type = eUniformValue_Vec2; value.values[0] = x; value.values[1] = y;
    return StoreValue(name, value);
}

bool cGLSLProgram::SetVec3f(const tString& name, float x, float y, float z)
{
    sUniformValue value; value.type = eUniformValue_Vec3; value.values[0] = x; value.values[1] = y; value.values[2] = z;
    return StoreValue(name, value);
}

bool cGLSLProgram::SetVec4f(const tString& name, float x, float y, float z, float w)
{
    sUniformValue value; value.type = eUniformValue_Vec4; value.values[0] = x; value.values[1] = y; value.values[2] = z; value.values[3] = w;
    return StoreValue(name, value);
}

bool cGLSLProgram::SetMatrixf(const tString& name, const cMatrixf& matrix)
{
    sUniformValue value; value.type = eUniformValue_Matrix;
    std::memcpy(value.values, &matrix.m[0][0], sizeof(float) * 16);
    return StoreValue(name, value);
}

bool cGLSLProgram::SetMatrixf(const tString& name, eGpuProgramMatrix matrixType, eGpuProgramMatrixOp op)
{
    sUniformValue value; value.type = eUniformValue_StateMatrix; value.matrixType = matrixType; value.matrixOp = op;
    return StoreValue(name, value);
}

bool cGLSLProgram::SetTexture(const tString& name, iTexture* texture, bool autoDisable)
{
    (void)autoDisable;
    sUniformValue value; value.type = eUniformValue_Texture; value.texture = texture;
    value.unit = 0;
    /* Honour common texture-unit suffixes (tex0, texture1, texUnit2). */
    int end = (int)name.size() - 1;
    while (end >= 0 && name[(size_t)end] >= '0' && name[(size_t)end] <= '9') --end;
    if (end < (int)name.size() - 1) value.unit = std::atoi(name.c_str() + end + 1);
    return StoreValue(name, value);
}

bool cGLSLProgram::SetTextureToUnit(int unit, iTexture* texture)
{
    if (unit < 0 || unit >= MAX_TEXTUREUNITS) return false;
    mTextureUnits[unit] = texture;
    if (slActiveProgram != 0 &&
        ((mProgramType == eGpuProgramType_Vertex && spCurrentVertex == this) ||
         (mProgramType == eGpuProgramType_Fragment && spCurrentFragment == this)))
        ApplyTextureUnits(slActiveProgram);
    return true;
}

static GLenum HPLTargetToGL(eTextureTarget target)
{
    switch (target)
    {
        case eTextureTarget_1D: return GL_TEXTURE_1D;
        case eTextureTarget_2D: return GL_TEXTURE_2D;
        case eTextureTarget_CubeMap: return GL_TEXTURE_CUBE_MAP;
        case eTextureTarget_Rect: return GL_TEXTURE_RECTANGLE_ARB;
        case eTextureTarget_3D: return GL_TEXTURE_3D;
        default: return GL_TEXTURE_2D;
    }
}

void cGLSLProgram::ApplyValue(GLuint program, const std::string& name, const sUniformValue& value) const
{
    GLint location = glGetUniformLocation(program, name.c_str());
    if (location < 0) return;
    switch (value.type)
    {
        case eUniformValue_Float: glUniform1f(location, value.values[0]); break;
        case eUniformValue_Vec2: glUniform2f(location, value.values[0], value.values[1]); break;
        case eUniformValue_Vec3: glUniform3f(location, value.values[0], value.values[1], value.values[2]); break;
        case eUniformValue_Vec4: glUniform4f(location, value.values[0], value.values[1], value.values[2], value.values[3]); break;
        case eUniformValue_Matrix:
            /* HPL matrices are stored row-major; transpose when uploading. */
            glUniformMatrix4fv(location, 1, GL_TRUE, value.values);
            break;
        case eUniformValue_StateMatrix:
        {
            GLenum matrixEnum = GL_MODELVIEW_MATRIX;
            GLfloat matrix[16];
            if (value.matrixType == eGpuProgramMatrix_ViewProjection)
            {
                /* There is no portable GL_MODELVIEW_PROJECTION_MATRIX query.
                   Compose projection * model-view explicitly using OpenGL's
                   column-major matrix layout. */
                GLfloat modelView[16];
                GLfloat projection[16];
                glGetFloatv(GL_MODELVIEW_MATRIX, modelView);
                glGetFloatv(GL_PROJECTION_MATRIX, projection);
                for (int col = 0; col < 4; ++col)
                    for (int row = 0; row < 4; ++row)
                    {
                        GLfloat v = 0.0f;
                        for (int k = 0; k < 4; ++k)
                            v += projection[k * 4 + row] * modelView[col * 4 + k];
                        matrix[col * 4 + row] = v;
                    }
            }
            else
            {
                switch (value.matrixType)
                {
                    case eGpuProgramMatrix_View: matrixEnum = GL_MODELVIEW_MATRIX; break;
                    case eGpuProgramMatrix_Projection: matrixEnum = GL_PROJECTION_MATRIX; break;
                    case eGpuProgramMatrix_Texture: matrixEnum = GL_TEXTURE_MATRIX; break;
                    default: break;
                }
                glGetFloatv(matrixEnum, matrix);
            }
            /* Matrix data returned by OpenGL is column-major. */
            if (value.matrixOp == eGpuProgramMatrixOp_Transpose ||
                value.matrixOp == eGpuProgramMatrixOp_InverseTranspose)
            {
                GLfloat transposed[16];
                for (int row = 0; row < 4; ++row)
                    for (int col = 0; col < 4; ++col)
                        transposed[col * 4 + row] = matrix[row * 4 + col];
                std::memcpy(matrix, transposed, sizeof(matrix));
            }
            if (value.matrixOp == eGpuProgramMatrixOp_Inverse ||
                value.matrixOp == eGpuProgramMatrixOp_InverseTranspose)
            {
                /* Gauss-Jordan inversion; a singular state matrix is left unchanged. */
                double a[4][8];
                for (int row = 0; row < 4; ++row) {
                    for (int col = 0; col < 4; ++col) a[row][col] = matrix[col * 4 + row];
                    for (int col = 0; col < 4; ++col) a[row][col + 4] = (row == col) ? 1.0 : 0.0;
                }
                bool invertible = true;
                for (int pivot = 0; pivot < 4; ++pivot) {
                    int best = pivot;
                    for (int row = pivot + 1; row < 4; ++row)
                        if (std::fabs(a[row][pivot]) > std::fabs(a[best][pivot])) best = row;
                    if (std::fabs(a[best][pivot]) < 1.0e-12) { invertible = false; break; }
                    if (best != pivot) for (int col = 0; col < 8; ++col) { double t = a[pivot][col]; a[pivot][col] = a[best][col]; a[best][col] = t; }
                    double divisor = a[pivot][pivot];
                    for (int col = 0; col < 8; ++col) a[pivot][col] /= divisor;
                    for (int row = 0; row < 4; ++row) if (row != pivot) {
                        double factor = a[row][pivot];
                        for (int col = 0; col < 8; ++col) a[row][col] -= factor * a[pivot][col];
                    }
                }
                if (invertible) {
                    GLfloat inverse[16];
                    for (int row = 0; row < 4; ++row)
                        for (int col = 0; col < 4; ++col) inverse[col * 4 + row] = (GLfloat)a[row][col + 4];
                    std::memcpy(matrix, inverse, sizeof(matrix));
                }
            }
            glUniformMatrix4fv(location, 1, GL_FALSE, matrix);
            break;
        }
        case eUniformValue_Texture:
        {
            glUniform1i(location, value.unit);
            if (value.texture) {
                GLint oldActiveTexture = GL_TEXTURE0;
                glGetIntegerv(GL_ACTIVE_TEXTURE, &oldActiveTexture);
                cSDLTexture* tex = static_cast<cSDLTexture*>(value.texture);
                glActiveTexture(GL_TEXTURE0 + value.unit);
                glBindTexture(HPLTargetToGL(value.texture->GetTarget()), tex->GetTextureHandle());
                glActiveTexture((GLenum)oldActiveTexture);
            }
            break;
        }
    }
}

void cGLSLProgram::ApplyUniforms(GLuint program) const
{
    std::map<std::string, sUniformValue>::const_iterator it;
    for (it = mUniforms.begin(); it != mUniforms.end(); ++it)
        ApplyValue(program, it->first, it->second);
}

void cGLSLProgram::ApplyTextureUnits(GLuint program) const
{
    /* The original Cg Bind/UnBind calls did not change GL_ACTIVE_TEXTURE.
       HPL's fixed-function multipass path uses the current unit for subsequent
       glTexEnv/glTexEnvColor operations, so sampler setup must be state-neutral. */
    GLint oldActiveTexture = GL_TEXTURE0;
    glGetIntegerv(GL_ACTIVE_TEXTURE, &oldActiveTexture);
    GLint uniformCount = 0;
    GLint maxNameLength = 0;
    glGetProgramiv(program, GL_ACTIVE_UNIFORMS, &uniformCount);
    glGetProgramiv(program, GL_ACTIVE_UNIFORM_MAX_LENGTH, &maxNameLength);
    if (uniformCount <= 0 || maxNameLength <= 0)
    {
        glActiveTexture((GLenum)oldActiveTexture);
        return;
    }
    std::vector<GLchar> name((size_t)maxNameLength + 1, 0);
    int nextSampler = 0;
    for (GLint i = 0; i < uniformCount; ++i)
    {
        GLsizei written = 0;
        GLint size = 0;
        GLenum type = 0;
        glGetActiveUniform(program, (GLuint)i, maxNameLength, &written, &size, &type, &name[0]);
        if (type != GL_SAMPLER_1D && type != GL_SAMPLER_2D && type != GL_SAMPLER_3D &&
            type != GL_SAMPLER_CUBE && type != GL_SAMPLER_2D_RECT) continue;
        std::string uniformName(&name[0], (size_t)written);
        int unit = nextSampler++;
        int end = (int)uniformName.size() - 1;
        while (end >= 0 && uniformName[(size_t)end] >= '0' && uniformName[(size_t)end] <= '9') --end;
        if (end < (int)uniformName.size() - 1) unit = std::atoi(uniformName.c_str() + end + 1);
        if (unit < 0 || unit >= MAX_TEXTUREUNITS) continue;
        GLint location = glGetUniformLocation(program, uniformName.c_str());
        if (location >= 0) glUniform1i(location, unit);
        std::map<int, iTexture*>::const_iterator texIt = mTextureUnits.find(unit);
        if (texIt != mTextureUnits.end() && texIt->second)
        {
            cSDLTexture* texture = static_cast<cSDLTexture*>(texIt->second);
            glActiveTexture(GL_TEXTURE0 + unit);
            glBindTexture(HPLTargetToGL(texIt->second->GetTarget()), texture->GetTextureHandle());
        }
    }
    glActiveTexture((GLenum)oldActiveTexture);
}

void cGLSLProgram::ShutdownGLSL()
{
    glUseProgram(0);
    std::map<unsigned long long, GLuint>::iterator it;
    for (it = smLinkedPrograms.begin(); it != smLinkedPrograms.end(); ++it)
        if (it->second) glDeleteProgram(it->second);
    smLinkedPrograms.clear();
    /* Linked programs first, then their attached shader objects. */
    for (size_t i = 0; i < smShadersToDelete.size(); ++i)
        if (smShadersToDelete[i]) glDeleteShader(smShadersToDelete[i]);
    smShadersToDelete.clear();
    slDefaultVertexShader = 0;
    slDefaultFragmentShader = 0;
    slActiveProgram = 0;
    spCurrentVertex = NULL;
    spCurrentFragment = NULL;
#if defined(__ANDROID__) || defined(HPL_USE_GLES)
    hplGlesShutdown();
#endif
}

} // namespace hpl
