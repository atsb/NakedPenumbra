/*
 * Copyright (C) 2006-2010 - Frictional Games
 *
 * This file is part of HPL1 Engine and is distributed under the GNU GPL v3
 * or (at your option) any later version.
 */
#ifndef HPL_GLSLPROGRAM_H
#define HPL_GLSLPROGRAM_H

#include <GL/GLee.h>
#include <map>
#include <string>
#include <vector>
#include "System/SystemTypes.h"
#include "Math/MathTypes.h"
#include "Graphics/GPUProgram.h"

namespace hpl {

class iTexture;

/*
 * GLSL stage wrapper for HPL1's old separate vertex/fragment-program API.
 * OpenGL GLSL programs must link both stages together, so Bind() composes the
 * active vertex and fragment stages into a cached linked program.  A default
 * compatibility-profile stage is used when only one stage has been selected.
 */
class cGLSLProgram : public iGpuProgram
{
public:
    cGLSLProgram(tString asName, eGpuProgramType aType);
    virtual ~cGLSLProgram();

    bool Reload();
    void Unload();
    void Destroy();
    tString GetProgramName() { return msName; }
    bool CreateFromFile(const tString& asFile, const tString& asEntry = "main");
    void Bind();
    void UnBind();

    bool SetFloat(const tString& asName, float afX);
    bool SetVec2f(const tString& asName, float afX, float afY);
    bool SetVec3f(const tString& asName, float afX, float afY, float afZ);
    bool SetVec4f(const tString& asName, float afX, float afY, float afZ, float afW);
    bool SetMatrixf(const tString& asName, const cMatrixf& mMtx);
    bool SetMatrixf(const tString& asName, eGpuProgramMatrix mType,
                    eGpuProgramMatrixOp mOp);
    bool SetTexture(const tString& asName, iTexture* apTexture, bool abAutoDisable = true);
    bool SetTextureToUnit(int alUnit, iTexture* apTexture);

    static void ShutdownGLSL();

private:
    enum eUniformValueType
    {
        eUniformValue_Float,
        eUniformValue_Vec2,
        eUniformValue_Vec3,
        eUniformValue_Vec4,
        eUniformValue_Matrix,
        eUniformValue_StateMatrix,
        eUniformValue_Texture
    };

    struct sUniformValue
    {
        eUniformValueType type;
        float values[16];
        iTexture* texture;
        int unit;
        eGpuProgramMatrix matrixType;
        eGpuProgramMatrixOp matrixOp;
        sUniformValue();
    };

    GLuint CompileStage(const std::string& source) const;
    std::string LoadSource(const tString& asFile) const;
    std::string GetFallbackSource() const;
    bool StoreValue(const tString& asName, const sUniformValue& value);
    void ApplyUniforms(GLuint program) const;
    void ApplyTextureUnits(GLuint program) const;
    void ApplyValue(GLuint program, const std::string& name,
                    const sUniformValue& value) const;

    static GLuint CompileBuiltinStage(GLenum stage, const char* source);
    static GLuint GetLinkedProgram(GLuint vertexShader, GLuint fragmentShader);
    static void ActivateCurrentPair();
    static GLuint GetDefaultVertexShader();
    static GLuint GetDefaultFragmentShader();
    static void ReportShaderLog(GLuint shader, const char* label);
    static void ReportProgramLog(GLuint program, const char* label);

    tString msName;
    tString msFile;
    tString msEntry;
    GLuint mShader;
    std::map<std::string, sUniformValue> mUniforms;
    std::map<int, iTexture*> mTextureUnits;

    static cGLSLProgram* spCurrentVertex;
    static cGLSLProgram* spCurrentFragment;
    static GLuint slActiveProgram;
    static GLuint slDefaultVertexShader;
    static GLuint slDefaultFragmentShader;
    static std::map<unsigned long long, GLuint> smLinkedPrograms;
    static std::vector<GLuint> smShadersToDelete;
};

} // namespace hpl
#endif // HPL_GLSLPROGRAM_H
