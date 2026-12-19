#if defined(__ANDROID__) || defined(HPL_USE_GLES)

#define HPL_GLES_IMPLEMENTATION
#include "Implementation/HplGLES.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#ifdef __ANDROID__
#include <android/log.h>
#define HPL_GLES_LOG(...) __android_log_print(ANDROID_LOG_INFO, "NakedPenumbraGLES", __VA_ARGS__)
#define HPL_GLES_ERR(...) __android_log_print(ANDROID_LOG_ERROR, "NakedPenumbraGLES", __VA_ARGS__)
#else
#define HPL_GLES_LOG(...) std::printf(__VA_ARGS__)
#define HPL_GLES_ERR(...) std::fprintf(stderr, __VA_ARGS__)
#endif

namespace {

static const int kMaxTexUnits = 8;
static const int kMaxMatrixStack = 32;

struct Mat4 {
    float m[16];
};

static Mat4 Mat4Identity() {
    Mat4 r;
    std::memset(r.m, 0, sizeof(r.m));
    r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1.0f;
    return r;
}

static Mat4 Mat4Multiply(const Mat4& a, const Mat4& b) {
    Mat4 r;
    for (int col = 0; col < 4; ++col) {
        for (int row = 0; row < 4; ++row) {
            float sum = 0.0f;
            for (int k = 0; k < 4; ++k) {
                sum += a.m[k * 4 + row] * b.m[col * 4 + k];
            }
            r.m[col * 4 + row] = sum;
        }
    }
    return r;
}

struct MatrixStack {
    Mat4 stack[kMaxMatrixStack];
    int top;
    MatrixStack() : top(0) { stack[0] = Mat4Identity(); }
    Mat4& current() { return stack[top]; }
    const Mat4& current() const { return stack[top]; }
    void push() {
        if (top + 1 < kMaxMatrixStack) {
            stack[top + 1] = stack[top];
            ++top;
        }
    }
    void pop() {
        if (top > 0) --top;
    }
    void reset() {
        top = 0;
        stack[0] = Mat4Identity();
    }
};

struct TexInfo {
    int width;
    int height;
    bool isRect;
    TexInfo() : width(1), height(1), isRect(false) {}
    TexInfo(int w, int h, bool rect = false) : width(w > 0 ? w : 1), height(h > 0 ? h : 1), isRect(rect) {}
};

struct SavedAttribState {
    GLboolean depthTest;
    GLboolean blend;
    GLboolean alphaTest;
    GLboolean scissorTest;
    GLboolean stencilTest;
    GLboolean cullFace;
    GLboolean fog;
    GLint viewport[4];
};

struct ImmVertex {
    float pos[4];
    float color[4];
    float tex[4][4];
};

struct GlesState {
    GLenum matrixMode;
    MatrixStack modelview;
    MatrixStack projection;
    MatrixStack texture[kMaxTexUnits];

    int activeTexUnit;
    int clientActiveTexUnit;
    GLuint boundTex2D[kMaxTexUnits];
    bool texEnabled[kMaxTexUnits];
    int texEnvMode[kMaxTexUnits];    float texEnvColor[kMaxTexUnits][4];

    bool alphaTestEnabled;
    GLenum alphaTestFunc;
    float alphaTestRef;

    bool clipPlaneEnabled;
    float clipPlane[4];

    bool fogEnabled;
    bool depthTestEnabled;
    bool blendEnabled;
    bool scissorTestEnabled;
    bool stencilTestEnabled;
    bool cullFaceEnabled;
    GLint viewport[4];

    float currentColor[4];
    float currentTexCoord[4][4];

    bool clientEnabled[7];
    GLuint userProgram;
    GLuint ffProgram;
    GLuint defaultFragShader;
    bool ffCompiled;

    std::map<GLuint, TexInfo> texInfos;
    std::map<GLuint, GLenum> shaderTypes;

    bool inBegin;
    GLenum beginMode;
    std::vector<ImmVertex> immVerts;

    std::vector<SavedAttribState> attribStack;

    std::vector<GLuint> quadTriIndices;

    GlesState() { reset(); }

    void reset() {
        matrixMode = GL_MODELVIEW;
        modelview.reset();
        projection.reset();
        for (int i = 0; i < kMaxTexUnits; ++i) {
            texture[i].reset();
            boundTex2D[i] = 0;
            texEnabled[i] = false;
            texEnvMode[i] = 0;
            texEnvColor[i][0] = texEnvColor[i][1] = texEnvColor[i][2] = texEnvColor[i][3] = 0.0f;
        }
        activeTexUnit = 0;
        clientActiveTexUnit = 0;
        alphaTestEnabled = false;
        alphaTestFunc = GL_ALWAYS;
        alphaTestRef = 0.0f;
        clipPlaneEnabled = false;
        clipPlane[0] = clipPlane[1] = clipPlane[2] = clipPlane[3] = 0.0f;
        fogEnabled = false;
        depthTestEnabled = false;
        blendEnabled = false;
        scissorTestEnabled = false;
        stencilTestEnabled = false;
        cullFaceEnabled = false;
        viewport[0] = viewport[1] = 0;
        viewport[2] = 800;
        viewport[3] = 600;
        currentColor[0] = currentColor[1] = currentColor[2] = currentColor[3] = 1.0f;
        for (int i = 0; i < 4; ++i) {
            currentTexCoord[i][0] = 0.0f;
            currentTexCoord[i][1] = 0.0f;
            currentTexCoord[i][2] = 0.0f;
            currentTexCoord[i][3] = 1.0f;
        }
        for (int i = 0; i < 7; ++i) clientEnabled[i] = false;
        userProgram = 0;
        ffProgram = 0;
        defaultFragShader = 0;
        ffCompiled = false;
        inBegin = false;
        beginMode = GL_TRIANGLES;
        immVerts.clear();
        attribStack.clear();
    }

    MatrixStack& activeStack() {
        if (matrixMode == GL_PROJECTION) return projection;
        if (matrixMode == GL_TEXTURE) return texture[activeTexUnit < kMaxTexUnits ? activeTexUnit : 0];
        return modelview;
    }
};

static GlesState gState;

static GLenum RemapTexTarget(GLenum target) {
    if (target == GL_TEXTURE_1D || target == GL_TEXTURE_RECTANGLE_ARB) return GL_TEXTURE_2D;
    return target;
}

static GLint RemapWrapParam(GLint param) {
    if (param == GL_CLAMP || param == GL_CLAMP_TO_BORDER) return GL_CLAMP_TO_EDGE;
    return param;
}

static void SanitizeTexFormats(GLint internalFormat, GLenum format, GLenum type,
                               GLint& outInternal, GLenum& outFormat, bool& outSwapRB) {
    outSwapRB = false;
    outFormat = format;
    if (format == GL_BGR || format == GL_BGR_EXT) {
        outFormat = GL_RGB;
        outSwapRB = true;
    } else if (format == GL_BGRA || format == GL_BGRA_EXT) {
        outFormat = GL_RGBA;
        outSwapRB = true;
    }

    if (internalFormat == 1) outInternal = GL_LUMINANCE;
    else if (internalFormat == 2) outInternal = GL_LUMINANCE_ALPHA;
    else if (internalFormat == 3) outInternal = GL_RGB;
    else if (internalFormat == 4) outInternal = GL_RGBA;
    else if (internalFormat == GL_RGBA8 && outFormat == GL_RGBA && type == GL_UNSIGNED_BYTE) outInternal = GL_RGBA;
    else if (internalFormat == GL_RGB8 && outFormat == GL_RGB && type == GL_UNSIGNED_BYTE) outInternal = GL_RGB;
    else if (internalFormat == GL_BGR || internalFormat == GL_BGR_EXT) outInternal = GL_RGB;
    else if (internalFormat == GL_BGRA || internalFormat == GL_BGRA_EXT) outInternal = GL_RGBA;
    else outInternal = internalFormat;

    if (outInternal == GL_RGBA && outFormat == GL_RGB) outInternal = GL_RGB;
    if (outInternal == GL_RGB && outFormat == GL_RGBA) outInternal = GL_RGBA;
}

static void SwizzleRB(const void* src, std::vector<unsigned char>& dst, int width, int height, int channels) {
    const size_t count = (size_t)width * (size_t)height;
    dst.resize(count * (size_t)channels);
    const unsigned char* s = static_cast<const unsigned char*>(src);
    for (size_t i = 0; i < count; ++i) {
        const size_t o = i * (size_t)channels;
        dst[o + 0] = s[o + 2];
        dst[o + 1] = s[o + 1];
        dst[o + 2] = s[o + 0];
        if (channels == 4) dst[o + 3] = s[o + 3];
    }
}

static const char* kFFVertexShaderSrc =
    "#version 100\n"
    "precision highp float;\n"
    "attribute vec4 a_Position;\n"
    "attribute vec3 a_Normal;\n"
    "attribute vec4 a_Color;\n"
    "attribute vec4 a_TexCoord0;\n"
    "attribute vec4 a_TexCoord1;\n"
    "attribute vec4 a_TexCoord2;\n"
    "attribute vec4 a_TexCoord3;\n"
    "uniform mat4 hpl_ModelViewProjectionMatrix;\n"
    "uniform mat4 hpl_ModelViewMatrix;\n"
    "uniform mat4 hpl_TextureMatrix0;\n"
    "uniform mat4 hpl_TextureMatrix1;\n"
    "varying vec4 hplColor0;\n"
    "varying vec4 hplTexCoord0;\n"
    "varying vec4 hplTexCoord1;\n"
    "varying vec4 hplTexCoord2;\n"
    "varying vec4 hplTexCoord3;\n"
    "varying vec4 v_EyePos;\n"
    "void main() {\n"
    "    v_EyePos = hpl_ModelViewMatrix * a_Position;\n"
    "    gl_Position = hpl_ModelViewProjectionMatrix * a_Position;\n"
    "    hplColor0 = a_Color;\n"
    "    hplTexCoord0 = hpl_TextureMatrix0 * a_TexCoord0;\n"
    "    hplTexCoord1 = hpl_TextureMatrix1 * a_TexCoord1;\n"
    "    hplTexCoord2 = a_TexCoord2;\n"
    "    hplTexCoord3 = a_TexCoord3;\n"
    "}\n";

static const char* kFFFragmentShaderSrc =
    "#version 100\n"
    "precision highp float;\n"
    "uniform sampler2D u_Tex0;\n"
    "uniform sampler2D u_Tex1;\n"
    "uniform sampler2D u_Tex2;\n"
    "uniform sampler2D u_Tex3;\n"
    "uniform int u_TexEnabled0;\n"
    "uniform int u_TexEnabled1;\n"
    "uniform int u_TexEnabled2;\n"
    "uniform int u_TexEnabled3;\n"
    "uniform int u_TexEnvMode0;\n"
    "uniform int u_TexEnvMode1;\n"
    "uniform vec4 u_TexEnvColor1;\n"
    "uniform vec2 u_TexCoordScale0;\n"
    "uniform int hpl_AlphaTestEnabled;\n"
    "uniform int hpl_AlphaTestFunc;\n"
    "uniform float hpl_AlphaTestRef;\n"
    "varying vec4 hplColor0;\n"
    "varying vec4 hplTexCoord0;\n"
    "varying vec4 hplTexCoord1;\n"
    "varying vec4 hplTexCoord2;\n"
    "varying vec4 hplTexCoord3;\n"
    "void main() {\n"
    "    vec4 col = hplColor0;\n"
    "    if (u_TexEnabled0 != 0) {\n"
    "        vec4 t0 = texture2D(u_Tex0, hplTexCoord0.xy * u_TexCoordScale0);\n"
    "        if (u_TexEnvMode0 == 1) col = t0;\n"
    "        else if (u_TexEnvMode0 == 2) col = vec4(col.rgb + t0.rgb, col.a * t0.a);\n"
    "        else col *= t0;\n"
    "    }\n"
    "    if (u_TexEnabled1 != 0) {\n"
    "        vec4 t1 = texture2D(u_Tex1, hplTexCoord1.xy);\n"
    "        if (u_TexEnvMode1 == 1) col = t1;\n"
    "        else if (u_TexEnvMode1 == 2) col = vec4(col.rgb + t1.rgb, col.a * t1.a);\n"
    "        else if (u_TexEnvMode1 == 3) {\n"
    "            float d = clamp(dot(2.0 * col.rgb - 1.0, 2.0 * t1.rgb - 1.0), 0.0, 1.0);\n"
    "            col = vec4(d, d, d, col.a);\n"
    "        } else if (u_TexEnvMode1 == 4) {\n"
    "            col = mix(col, t1, u_TexEnvColor1.a);\n"
    "        } else col *= t1;\n"
    "    }\n"
    "    if (u_TexEnabled2 != 0) {\n"
    "        col *= texture2D(u_Tex2, hplTexCoord2.xy);\n"
    "    }\n"
    "    if (u_TexEnabled3 != 0) {\n"
    "        col *= texture2D(u_Tex3, hplTexCoord3.xy);\n"
    "    }\n"
    "    if (hpl_AlphaTestEnabled != 0) {\n"
    "        if (hpl_AlphaTestFunc == 512) discard;\n"
    "        else if (hpl_AlphaTestFunc == 513 && !(col.a < hpl_AlphaTestRef)) discard;\n"
    "        else if (hpl_AlphaTestFunc == 514 && !(col.a == hpl_AlphaTestRef)) discard;\n"
    "        else if (hpl_AlphaTestFunc == 515 && !(col.a <= hpl_AlphaTestRef)) discard;\n"
    "        else if (hpl_AlphaTestFunc == 516 && !(col.a > hpl_AlphaTestRef)) discard;\n"
    "        else if (hpl_AlphaTestFunc == 517 && !(col.a != hpl_AlphaTestRef)) discard;\n"
    "        else if (hpl_AlphaTestFunc == 518 && !(col.a >= hpl_AlphaTestRef)) discard;\n"
    "    }\n"
    "    gl_FragColor = col;\n"
    "}\n";

static GLuint CompileRawShader(GLenum type, const char* src) {
    GLuint s = glCreateShader(type);
    if (!s) return 0;
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    GLint ok = GL_FALSE;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char buf[1024];
        buf[0] = '\0';
        glGetShaderInfoLog(s, sizeof(buf), NULL, buf);
        HPL_GLES_ERR("Built-in FF shader compile error: %s", buf);
        glDeleteShader(s);
        return 0;
    }
    return s;
}

static void EnsureFFProgram() {
    if (gState.ffCompiled) return;
    gState.ffCompiled = true;

    GLuint vs = CompileRawShader(GL_VERTEX_SHADER, kFFVertexShaderSrc);
    GLuint fs = CompileRawShader(GL_FRAGMENT_SHADER, kFFFragmentShaderSrc);
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return;
    }
    gState.defaultFragShader = fs;

    GLuint prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glBindAttribLocation(prog, 0, "a_Position");
    glBindAttribLocation(prog, 1, "a_Normal");
    glBindAttribLocation(prog, 2, "a_Color");
    glBindAttribLocation(prog, 3, "a_TexCoord0");
    glBindAttribLocation(prog, 4, "a_TexCoord1");
    glBindAttribLocation(prog, 5, "a_TexCoord2");
    glBindAttribLocation(prog, 6, "a_TexCoord3");
    glLinkProgram(prog);
    GLint ok = GL_FALSE;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    glDeleteShader(vs);
    if (!ok) {
        char buf[1024];
        buf[0] = '\0';
        glGetProgramInfoLog(prog, sizeof(buf), NULL, buf);
        HPL_GLES_ERR("Built-in FF program link error: %s", buf);
        glDeleteProgram(prog);
        return;
    }
    gState.ffProgram = prog;
}

static void SyncProgramUniforms(GLuint prog) {
    if (!prog) return;

    GLint loc;
    loc = glGetUniformLocation(prog, "hpl_ModelViewProjectionMatrix");
    if (loc >= 0) {
        Mat4 mvp = Mat4Multiply(gState.projection.current(), gState.modelview.current());
        glUniformMatrix4fv(loc, 1, GL_FALSE, mvp.m);
    }
    loc = glGetUniformLocation(prog, "hpl_ModelViewMatrix");
    if (loc >= 0) {
        glUniformMatrix4fv(loc, 1, GL_FALSE, gState.modelview.current().m);
    }
    loc = glGetUniformLocation(prog, "hpl_ProjectionMatrix");
    if (loc >= 0) {
        glUniformMatrix4fv(loc, 1, GL_FALSE, gState.projection.current().m);
    }
    loc = glGetUniformLocation(prog, "hpl_TextureMatrix0");
    if (loc >= 0) {
        glUniformMatrix4fv(loc, 1, GL_FALSE, gState.texture[0].current().m);
    }
    loc = glGetUniformLocation(prog, "hpl_TextureMatrix1");
    if (loc >= 0) {
        glUniformMatrix4fv(loc, 1, GL_FALSE, gState.texture[1].current().m);
    }

    char nameBuf[32];
    for (int i = 0; i < kMaxTexUnits; ++i) {
        std::snprintf(nameBuf, sizeof(nameBuf), "hpl_TexInvSize%d", i);
        loc = glGetUniformLocation(prog, nameBuf);
        if (loc >= 0) {
            float invW = 1.0f, invH = 1.0f;
            GLuint texId = gState.boundTex2D[i];
            std::map<GLuint, TexInfo>::const_iterator it = gState.texInfos.find(texId);
            if (it != gState.texInfos.end()) {
                invW = 1.0f / (float)it->second.width;
                invH = 1.0f / (float)it->second.height;
            }
            glUniform2f(loc, invW, invH);
        }
    }

    loc = glGetUniformLocation(prog, "hpl_AlphaTestEnabled");
    if (loc >= 0) glUniform1i(loc, gState.alphaTestEnabled ? 1 : 0);
    loc = glGetUniformLocation(prog, "hpl_AlphaTestFunc");
    if (loc >= 0) glUniform1i(loc, (GLint)gState.alphaTestFunc);
    loc = glGetUniformLocation(prog, "hpl_AlphaTestRef");
    if (loc >= 0) glUniform1f(loc, gState.alphaTestRef);

    for (int i = 0; i < 4; ++i) {
        std::snprintf(nameBuf, sizeof(nameBuf), "u_Tex%d", i);
        loc = glGetUniformLocation(prog, nameBuf);
        if (loc >= 0) glUniform1i(loc, i);

        std::snprintf(nameBuf, sizeof(nameBuf), "u_TexEnabled%d", i);
        loc = glGetUniformLocation(prog, nameBuf);
        if (loc >= 0) glUniform1i(loc, gState.texEnabled[i] ? 1 : 0);

        if (i < 2) {
            std::snprintf(nameBuf, sizeof(nameBuf), "u_TexEnvMode%d", i);
            loc = glGetUniformLocation(prog, nameBuf);
            if (loc >= 0) glUniform1i(loc, gState.texEnvMode[i]);
        }
    }
    loc = glGetUniformLocation(prog, "u_TexEnvColor1");
    if (loc >= 0) {
        glUniform4fv(loc, 1, gState.texEnvColor[1]);
    }
    loc = glGetUniformLocation(prog, "u_TexCoordScale0");
    if (loc >= 0) {
        float sx = 1.0f, sy = 1.0f;
        GLuint texId = gState.boundTex2D[0];
        std::map<GLuint, TexInfo>::const_iterator it = gState.texInfos.find(texId);
        if (it != gState.texInfos.end() && it->second.isRect) {
            sx = 1.0f / (float)it->second.width;
            sy = 1.0f / (float)it->second.height;
        }
        glUniform2f(loc, sx, sy);
    }
}

static GLuint PrepareDrawProgram() {
    GLuint prog = gState.userProgram;
    if (prog == 0) {
        EnsureFFProgram();
        prog = gState.ffProgram;
        if (prog) glUseProgram(prog);
    }
    if (prog) {
        SyncProgramUniforms(prog);
    }
    return prog;
}

static bool IsIdentChar(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_';
}

static std::string ReplaceWholeWord(const std::string& src, const std::string& from, const std::string& to) {
    std::string out;
    out.reserve(src.size() + 64);
    size_t pos = 0;
    while (pos < src.size()) {
        size_t found = src.find(from, pos);
        if (found == std::string::npos) {
            out.append(src, pos, std::string::npos);
            break;
        }
        bool leftOk = (found == 0) || !IsIdentChar(src[found - 1]);
        bool rightOk = (found + from.size() >= src.size()) || !IsIdentChar(src[found + from.size()]);
        if (leftOk && rightOk) {
            out.append(src, pos, found - pos);
            out.append(to);
            pos = found + from.size();
        } else {
            out.append(src, pos, found - pos + 1);
            pos = found + 1;
        }
    }
    return out;
}

static std::string RewriteTexture1D(const std::string& src) {
    std::string out;
    out.reserve(src.size() + 64);
    size_t pos = 0;
    const std::string token = "texture1D";
    while (pos < src.size()) {
        size_t found = src.find(token, pos);
        if (found == std::string::npos) {
            out.append(src, pos, std::string::npos);
            break;
        }
        bool leftOk = (found == 0) || !IsIdentChar(src[found - 1]);
        size_t after = found + token.size();
        while (after < src.size() && (src[after] == ' ' || src[after] == '\t')) ++after;
        if (!leftOk || after >= src.size() || src[after] != '(') {
            out.append(src, pos, found - pos + 1);
            pos = found + 1;
            continue;
        }
        int depth = 0;
        size_t commaPos = std::string::npos;
        size_t endPos = std::string::npos;
        for (size_t i = after; i < src.size(); ++i) {
            if (src[i] == '(') ++depth;
            else if (src[i] == ')') {
                --depth;
                if (depth == 0) { endPos = i; break; }
            } else if (src[i] == ',' && depth == 1 && commaPos == std::string::npos) {
                commaPos = i;
            }
        }
        if (commaPos == std::string::npos || endPos == std::string::npos) {
            out.append(src, pos, found - pos + 1);
            pos = found + 1;
            continue;
        }
        std::string arg0 = src.substr(after + 1, commaPos - (after + 1));
        std::string arg1 = src.substr(commaPos + 1, endPos - (commaPos + 1));
        out.append(src, pos, found - pos);
        out.append("texture2D(");
        out.append(arg0);
        out.append(", vec2(");
        out.append(arg1);
        out.append(", 0.5))");
        pos = endPos + 1;
    }
    return out;
}

static std::string RewriteTexture2DRect(const std::string& src, const std::map<std::string, int>& rectUnits) {
    std::string out;
    out.reserve(src.size() + 64);
    size_t pos = 0;
    const std::string token = "texture2DRect";
    while (pos < src.size()) {
        size_t found = src.find(token, pos);
        if (found == std::string::npos) {
            out.append(src, pos, std::string::npos);
            break;
        }
        bool leftOk = (found == 0) || !IsIdentChar(src[found - 1]);
        size_t after = found + token.size();
        while (after < src.size() && (src[after] == ' ' || src[after] == '\t')) ++after;
        if (!leftOk || after >= src.size() || src[after] != '(') {
            out.append(src, pos, found - pos + 1);
            pos = found + 1;
            continue;
        }
        int depth = 0;
        size_t commaPos = std::string::npos;
        size_t endPos = std::string::npos;
        for (size_t i = after; i < src.size(); ++i) {
            if (src[i] == '(') ++depth;
            else if (src[i] == ')') {
                --depth;
                if (depth == 0) { endPos = i; break; }
            } else if (src[i] == ',' && depth == 1 && commaPos == std::string::npos) {
                commaPos = i;
            }
        }
        if (commaPos == std::string::npos || endPos == std::string::npos) {
            out.append(src, pos, found - pos + 1);
            pos = found + 1;
            continue;
        }
        std::string arg0 = src.substr(after + 1, commaPos - (after + 1));
        std::string arg1 = src.substr(commaPos + 1, endPos - (commaPos + 1));
        std::string trimmed = arg0;
        while (!trimmed.empty() && (trimmed.front() == ' ' || trimmed.front() == '\t')) trimmed.erase(trimmed.begin());
        while (!trimmed.empty() && (trimmed.back() == ' ' || trimmed.back() == '\t')) trimmed.pop_back();
        int unit = 0;
        std::map<std::string, int>::const_iterator it = rectUnits.find(trimmed);
        if (it != rectUnits.end()) unit = it->second;

        char invUniform[32];
        std::snprintf(invUniform, sizeof(invUniform), "hpl_TexInvSize%d", unit);
        out.append(src, pos, found - pos);
        out.append("texture2D(");
        out.append(arg0);
        out.append(", (");
        out.append(arg1);
        out.append(") * ");
        out.append(invUniform);
        out.append(")");
        pos = endPos + 1;
    }
    return out;
}

static std::string FixImplicitIntToFloat(const std::string& src) {
    std::string out;
    out.reserve(src.size() + 128);
    size_t i = 0;
    const size_t n = src.size();
    bool lineStart = true;
    int bracketDepth = 0;

    while (i < n) {
        char c = src[i];
        if (lineStart && c == '#') {
            while (i < n && src[i] != '\n') out.push_back(src[i++]);
            continue;
        }
        if (c == '/' && i + 1 < n && src[i + 1] == '/') {
            while (i < n && src[i] != '\n') out.push_back(src[i++]);
            continue;
        }
        if (c == '/' && i + 1 < n && src[i + 1] == '*') {
            out.push_back(src[i++]);
            out.push_back(src[i++]);
            while (i < n) {
                if (src[i] == '*' && i + 1 < n && src[i + 1] == '/') {
                    out.push_back(src[i++]);
                    out.push_back(src[i++]);
                    break;
                }
                out.push_back(src[i++]);
            }
            continue;
        }
        if (c == '\n') {
            lineStart = true;
            out.push_back(c);
            ++i;
            continue;
        }
        if (c != ' ' && c != '\t' && c != '\r') lineStart = false;
        if (c == '[') { ++bracketDepth; out.push_back(c); ++i; continue; }
        if (c == ']') { if (bracketDepth > 0) --bracketDepth; out.push_back(c); ++i; continue; }

        if (bracketDepth == 0 && c >= '0' && c <= '9') {
            bool prevIsIdentOrDot = (i > 0) && (IsIdentChar(src[i - 1]) || src[i - 1] == '.');
            size_t j = i;
            while (j < n && src[j] >= '0' && src[j] <= '9') ++j;
            bool nextIsDotOrExpOrIdent = (j < n) && (src[j] == '.' || src[j] == 'e' || src[j] == 'E' || IsIdentChar(src[j]));
            out.append(src, i, j - i);
            if (!prevIsIdentOrDot && !nextIsDotOrExpOrIdent) {
                out.append(".0");
            }
            i = j;
            continue;
        }

        out.push_back(c);
        ++i;
    }
    return out;
}

static std::string TranslateGLSLToES(const std::string& input, GLenum shaderType) {
    if (input.find("#version 100") != std::string::npos ||
        input.find("#version 300 es") != std::string::npos) {
        return input;
    }

    std::string body;
    body.reserve(input.size() + 256);
    std::map<std::string, int> rectUnits;

    size_t lineStart = 0;
    while (lineStart < input.size()) {
        size_t lineEnd = input.find('\n', lineStart);
        if (lineEnd == std::string::npos) lineEnd = input.size();
        std::string line = input.substr(lineStart, lineEnd - lineStart);
        lineStart = (lineEnd < input.size()) ? lineEnd + 1 : input.size();

        if (!line.empty() && line.back() == '\r') line.pop_back();

        if (line.find("#version") != std::string::npos) continue;
        if (line.find("#extension") != std::string::npos &&
            line.find("GL_ARB_texture_rectangle") != std::string::npos) continue;

        if (shaderType == GL_VERTEX_SHADER) {
            if (line.find("gl_FrontColor") != std::string::npos &&
                line.find("gl_Position") == std::string::npos) continue;
            if (line.find("gl_TexCoord[") != std::string::npos &&
                line.find("gl_Position") == std::string::npos) continue;
        }

        size_t rectPos = line.find("sampler2DRect");
        if (rectPos != std::string::npos) {
            size_t nameStart = rectPos + 13;
            while (nameStart < line.size() && (line[nameStart] == ' ' || line[nameStart] == '\t')) ++nameStart;
            size_t nameEnd = nameStart;
            while (nameEnd < line.size() && IsIdentChar(line[nameEnd])) ++nameEnd;
            if (nameEnd > nameStart) {
                std::string uName = line.substr(nameStart, nameEnd - nameStart);
                int unit = 0;
                int end = (int)uName.size() - 1;
                while (end >= 0 && uName[(size_t)end] >= '0' && uName[(size_t)end] <= '9') --end;
                if (end < (int)uName.size() - 1) unit = std::atoi(uName.c_str() + end + 1);
                rectUnits[uName] = unit;
            }
            line.replace(rectPos, 13, "sampler2D");
        }

        size_t s1dPos = line.find("sampler1D");
        if (s1dPos != std::string::npos) {
            line.replace(s1dPos, 9, "sampler2D");
        }

        body.append(line);
        body.push_back('\n');
    }

    if (shaderType == GL_VERTEX_SHADER) {
        const char* dropTargets[] = { "gl_FrontColor", "gl_TexCoord[0]", "gl_TexCoord[1]", "gl_TexCoord[2]", "gl_TexCoord[3]" };
        for (int t = 0; t < 5; ++t) {
            size_t p = 0;
            while ((p = body.find(dropTargets[t], p)) != std::string::npos) {
                size_t semi = body.find(';', p);
                if (semi != std::string::npos) {
                    body.erase(p, semi - p + 1);
                } else {
                    break;
                }
            }
        }
    }

    std::string header =
        "#version 100\n"
        "precision highp float;\n"
        "mat3 hpl_transpose3(mat3 m) {\n"
        "    return mat3(\n"
        "        m[0][0], m[1][0], m[2][0],\n"
        "        m[0][1], m[1][1], m[2][1],\n"
        "        m[0][2], m[1][2], m[2][2]);\n"
        "}\n"
        "mat4 hpl_transpose4(mat4 m) {\n"
        "    return mat4(\n"
        "        m[0][0], m[1][0], m[2][0], m[3][0],\n"
        "        m[0][1], m[1][1], m[2][1], m[3][1],\n"
        "        m[0][2], m[1][2], m[2][2], m[3][2],\n"
        "        m[0][3], m[1][3], m[2][3], m[3][3]);\n"
        "}\n";
    body = ReplaceWholeWord(body, "transpose", "hpl_transpose3");
    if (shaderType == GL_VERTEX_SHADER) {
        header +=
            "attribute vec4 a_Position;\n"
            "attribute vec3 a_Normal;\n"
            "attribute vec4 a_Color;\n"
            "attribute vec4 a_TexCoord0;\n"
            "attribute vec4 a_TexCoord1;\n"
            "attribute vec4 a_TexCoord2;\n"
            "attribute vec4 a_TexCoord3;\n"
            "uniform mat4 hpl_ModelViewProjectionMatrix;\n"
            "uniform mat4 hpl_ModelViewMatrix;\n"
            "uniform mat4 hpl_ProjectionMatrix;\n";

        body = ReplaceWholeWord(body, "gl_Vertex", "a_Position");
        body = ReplaceWholeWord(body, "gl_Normal", "a_Normal");
        body = ReplaceWholeWord(body, "gl_Color", "a_Color");
        body = ReplaceWholeWord(body, "gl_MultiTexCoord0", "a_TexCoord0");
        body = ReplaceWholeWord(body, "gl_MultiTexCoord1", "a_TexCoord1");
        body = ReplaceWholeWord(body, "gl_MultiTexCoord2", "a_TexCoord2");
        body = ReplaceWholeWord(body, "gl_MultiTexCoord3", "a_TexCoord3");
        body = ReplaceWholeWord(body, "gl_ModelViewProjectionMatrix", "hpl_ModelViewProjectionMatrix");
        body = ReplaceWholeWord(body, "gl_ModelViewMatrix", "hpl_ModelViewMatrix");
        body = ReplaceWholeWord(body, "gl_ProjectionMatrix", "hpl_ProjectionMatrix");
    } else {
        std::map<int, bool> declaredUnits;
        for (std::map<std::string, int>::const_iterator it = rectUnits.begin(); it != rectUnits.end(); ++it) {
            if (!declaredUnits[it->second]) {
                char uDecl[64];
                std::snprintf(uDecl, sizeof(uDecl), "uniform vec2 hpl_TexInvSize%d;\n", it->second);
                header += uDecl;
                declaredUnits[it->second] = true;
            }
        }
        body = RewriteTexture1D(body);
        if (!rectUnits.empty()) {
            body = RewriteTexture2DRect(body, rectUnits);
        }
    }

    body = FixImplicitIntToFloat(body);

    if (shaderType == GL_FRAGMENT_SHADER) {
        header +=
            "uniform int hpl_AlphaTestEnabled;\n"
            "uniform int hpl_AlphaTestFunc;\n"
            "uniform float hpl_AlphaTestRef;\n";
        size_t lastBrace = body.rfind('}');
        if (lastBrace != std::string::npos) {
            const std::string alphaTestCode =
                "\n    if (hpl_AlphaTestEnabled != 0) {\n"
                "        float _hpl_a = gl_FragColor.a;\n"
                "        if (hpl_AlphaTestFunc == 512) discard;\n"
                "        else if (hpl_AlphaTestFunc == 513 && !(_hpl_a < hpl_AlphaTestRef)) discard;\n"
                "        else if (hpl_AlphaTestFunc == 514 && !(_hpl_a == hpl_AlphaTestRef)) discard;\n"
                "        else if (hpl_AlphaTestFunc == 515 && !(_hpl_a <= hpl_AlphaTestRef)) discard;\n"
                "        else if (hpl_AlphaTestFunc == 516 && !(_hpl_a > hpl_AlphaTestRef)) discard;\n"
                "        else if (hpl_AlphaTestFunc == 517 && !(_hpl_a != hpl_AlphaTestRef)) discard;\n"
                "        else if (hpl_AlphaTestFunc == 518 && !(_hpl_a >= hpl_AlphaTestRef)) discard;\n"
                "    }\n";
            body.insert(lastBrace, alphaTestCode);
        }
    }
    return header + body;
}

} // anonymous namespace

extern "C" {

GLboolean GLeeInit(void) {
    return GL_TRUE;
}

void hplGlesShutdown(void) {
    if (gState.ffProgram) glDeleteProgram(gState.ffProgram);
    if (gState.defaultFragShader) glDeleteShader(gState.defaultFragShader);
    gState.reset();
    gState.texInfos.clear();
    gState.shaderTypes.clear();
}

void hplGlesResetState(void) {
    gState.reset();
}

GLuint hplGlesGetDefaultFragmentShader(void) {
    EnsureFFProgram();
    return gState.defaultFragShader;
}

void glMatrixMode(GLenum mode) {
    gState.matrixMode = mode;
}

void glLoadIdentity(void) {
    gState.activeStack().current() = Mat4Identity();
}

void glLoadMatrixf(const GLfloat* m) {
    if (!m) return;
    std::memcpy(gState.activeStack().current().m, m, sizeof(float) * 16);
}

void glPushMatrix(void) {
    gState.activeStack().push();
}

void glPopMatrix(void) {
    gState.activeStack().pop();
}

void glOrtho(GLdouble left, GLdouble right, GLdouble bottom, GLdouble top, GLdouble zNear, GLdouble zFar) {
    Mat4 o = Mat4Identity();
    const double rl = right - left;
    const double tb = top - bottom;
    const double fn = zFar - zNear;
    if (rl == 0.0 || tb == 0.0 || fn == 0.0) return;
    o.m[0] = (float)(2.0 / rl);
    o.m[5] = (float)(2.0 / tb);
    o.m[10] = (float)(-2.0 / fn);
    o.m[12] = (float)(-(right + left) / rl);
    o.m[13] = (float)(-(top + bottom) / tb);
    o.m[14] = (float)(-(zFar + zNear) / fn);
    gState.activeStack().current() = Mat4Multiply(gState.activeStack().current(), o);
}

void glTranslatef(GLfloat x, GLfloat y, GLfloat z) {
    Mat4 t = Mat4Identity();
    t.m[12] = x;
    t.m[13] = y;
    t.m[14] = z;
    gState.activeStack().current() = Mat4Multiply(gState.activeStack().current(), t);
}

void glRotatef(GLfloat angle, GLfloat x, GLfloat y, GLfloat z) {
    float len = std::sqrt(x * x + y * y + z * z);
    if (len < 1e-6f) return;
    x /= len; y /= len; z /= len;
    const float rad = angle * 3.14159265358979323846f / 180.0f;
    const float c = std::cos(rad);
    const float s = std::sin(rad);
    const float ic = 1.0f - c;

    Mat4 r = Mat4Identity();
    r.m[0] = x * x * ic + c;     r.m[4] = x * y * ic - z * s; r.m[8]  = x * z * ic + y * s;
    r.m[1] = y * x * ic + z * s; r.m[5] = y * y * ic + c;     r.m[9]  = y * z * ic - x * s;
    r.m[2] = x * z * ic - y * s; r.m[6] = y * z * ic + x * s; r.m[10] = z * z * ic + c;
    gState.activeStack().current() = Mat4Multiply(gState.activeStack().current(), r);
}

void glScalef(GLfloat x, GLfloat y, GLfloat z) {
    Mat4 s = Mat4Identity();
    s.m[0] = x;
    s.m[5] = y;
    s.m[10] = z;
    gState.activeStack().current() = Mat4Multiply(gState.activeStack().current(), s);
}

static int ClientArrayToSlot(GLenum array) {
    switch (array) {
        case GL_VERTEX_ARRAY: return 0;
        case GL_NORMAL_ARRAY: return 1;
        case GL_COLOR_ARRAY:  return 2;
        case GL_TEXTURE_COORD_ARRAY:
            return (gState.clientActiveTexUnit >= 0 && gState.clientActiveTexUnit < 4)
                ? (3 + gState.clientActiveTexUnit) : -1;
        default: return -1;
    }
}

void glEnableClientState(GLenum array) {
    int slot = ClientArrayToSlot(array);
    if (slot >= 0) {
        gState.clientEnabled[slot] = true;
        glEnableVertexAttribArray((GLuint)slot);
    }
}

void glDisableClientState(GLenum array) {
    int slot = ClientArrayToSlot(array);
    if (slot >= 0) {
        gState.clientEnabled[slot] = false;
        glDisableVertexAttribArray((GLuint)slot);
        if (slot == 2) {
            glVertexAttrib4fv(2, gState.currentColor);
        }
    }
}

void glClientActiveTexture(GLenum texture) {
    int unit = (int)(texture - GL_TEXTURE0);
    if (unit >= 0 && unit < kMaxTexUnits) gState.clientActiveTexUnit = unit;
}

void glVertexPointer(GLint size, GLenum type, GLsizei stride, const void* pointer) {
    glVertexAttribPointer(0, size, type, GL_FALSE, stride, pointer);
}

void glNormalPointer(GLenum type, GLsizei stride, const void* pointer) {
    glVertexAttribPointer(1, 3, type, GL_FALSE, stride, pointer);
}

void glColorPointer(GLint size, GLenum type, GLsizei stride, const void* pointer) {
    GLboolean normalized = (type == GL_UNSIGNED_BYTE || type == GL_BYTE) ? GL_TRUE : GL_FALSE;
    glVertexAttribPointer(2, size, type, normalized, stride, pointer);
}

void glTexCoordPointer(GLint size, GLenum type, GLsizei stride, const void* pointer) {
    if (gState.clientActiveTexUnit >= 0 && gState.clientActiveTexUnit < 4) {
        glVertexAttribPointer((GLuint)(3 + gState.clientActiveTexUnit), size, type, GL_FALSE, stride, pointer);
    }
}

void glColor4f(GLfloat r, GLfloat g, GLfloat b, GLfloat a) {
    gState.currentColor[0] = r;
    gState.currentColor[1] = g;
    gState.currentColor[2] = b;
    gState.currentColor[3] = a;
    if (!gState.clientEnabled[2]) {
        glVertexAttrib4f(2, r, g, b, a);
    }
}

void glBegin(GLenum mode) {
    gState.inBegin = true;
    gState.beginMode = mode;
    gState.immVerts.clear();
}

void glTexCoord2f(GLfloat s, GLfloat t) {
    gState.currentTexCoord[0][0] = s;
    gState.currentTexCoord[0][1] = t;
    gState.currentTexCoord[0][2] = 0.0f;
    gState.currentTexCoord[0][3] = 1.0f;
}

void glTexCoord3f(GLfloat s, GLfloat t, GLfloat r) {
    gState.currentTexCoord[0][0] = s;
    gState.currentTexCoord[0][1] = t;
    gState.currentTexCoord[0][2] = r;
    gState.currentTexCoord[0][3] = 1.0f;
}

void glMultiTexCoord3f(GLenum target, GLfloat s, GLfloat t, GLfloat r) {
    int unit = (int)(target - GL_TEXTURE0);
    if (unit >= 0 && unit < 4) {
        gState.currentTexCoord[unit][0] = s;
        gState.currentTexCoord[unit][1] = t;
        gState.currentTexCoord[unit][2] = r;
        gState.currentTexCoord[unit][3] = 1.0f;
    }
}

void glVertex3f(GLfloat x, GLfloat y, GLfloat z) {
    if (!gState.inBegin) return;
    ImmVertex v;
    v.pos[0] = x; v.pos[1] = y; v.pos[2] = z; v.pos[3] = 1.0f;
    std::memcpy(v.color, gState.currentColor, sizeof(v.color));
    std::memcpy(v.tex, gState.currentTexCoord, sizeof(v.tex));
    gState.immVerts.push_back(v);
}

void glVertex2f(GLfloat x, GLfloat y) {
    glVertex3f(x, y, 0.0f);
}

void glEnd(void) {
    if (!gState.inBegin) return;
    gState.inBegin = false;
    if (gState.immVerts.empty()) return;

    GLint prevArrayBuf = 0, prevElemBuf = 0;
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &prevArrayBuf);
    glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &prevElemBuf);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);

    PrepareDrawProgram();

    std::vector<ImmVertex> drawVerts;
    GLenum drawMode = gState.beginMode;
    const ImmVertex* vertsPtr = &gState.immVerts[0];
    GLsizei vertCount = (GLsizei)gState.immVerts.size();

    if (drawMode == GL_QUADS) {
        drawMode = GL_TRIANGLES;
        const size_t numQuads = gState.immVerts.size() / 4;
        drawVerts.reserve(numQuads * 6);
        for (size_t q = 0; q < numQuads; ++q) {
            const ImmVertex& v0 = gState.immVerts[q * 4 + 0];
            const ImmVertex& v1 = gState.immVerts[q * 4 + 1];
            const ImmVertex& v2 = gState.immVerts[q * 4 + 2];
            const ImmVertex& v3 = gState.immVerts[q * 4 + 3];
            drawVerts.push_back(v0); drawVerts.push_back(v1); drawVerts.push_back(v2);
            drawVerts.push_back(v0); drawVerts.push_back(v2); drawVerts.push_back(v3);
        }
        vertsPtr = drawVerts.empty() ? NULL : &drawVerts[0];
        vertCount = (GLsizei)drawVerts.size();
    } else if (drawMode == GL_POLYGON) {
        drawMode = GL_TRIANGLE_FAN;
    }

    if (vertsPtr && vertCount > 0) {
        const GLsizei stride = (GLsizei)sizeof(ImmVertex);
        glEnableVertexAttribArray(0);
        glEnableVertexAttribArray(2);
        glEnableVertexAttribArray(3);
        glEnableVertexAttribArray(4);
        glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, stride, vertsPtr->pos);
        glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, stride, vertsPtr->color);
        glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, stride, vertsPtr->tex[0]);
        glVertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, stride, vertsPtr->tex[1]);

        glDrawArrays(drawMode, 0, vertCount);

        if (!gState.clientEnabled[0]) glDisableVertexAttribArray(0);
        if (!gState.clientEnabled[2]) {
            glDisableVertexAttribArray(2);
            glVertexAttrib4fv(2, gState.currentColor);
        }
        if (!gState.clientEnabled[3]) glDisableVertexAttribArray(3);
        if (!gState.clientEnabled[4]) glDisableVertexAttribArray(4);
    }

    glBindBuffer(GL_ARRAY_BUFFER, (GLuint)prevArrayBuf);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, (GLuint)prevElemBuf);
}

void glAlphaFunc(GLenum func, GLclampf ref) {
    gState.alphaTestFunc = func;
    gState.alphaTestRef = ref;
}

void glClipPlane(GLenum plane, const GLdouble* equation) {
    if (plane == GL_CLIP_PLANE0 && equation) {
        gState.clipPlane[0] = (float)equation[0];
        gState.clipPlane[1] = (float)equation[1];
        gState.clipPlane[2] = (float)equation[2];
        gState.clipPlane[3] = (float)equation[3];
    }
}

void glTexEnvi(GLenum target, GLenum pname, GLint param) {
    if (target != GL_TEXTURE_ENV) return;
    int u = gState.activeTexUnit;
    if (u < 0 || u >= kMaxTexUnits) return;
    if (pname == GL_TEXTURE_ENV_MODE) {
        if (param == GL_REPLACE) gState.texEnvMode[u] = 1;
        else if (param == GL_ADD) gState.texEnvMode[u] = 2;
        else if (param == GL_COMBINE_ARB) gState.texEnvMode[u] = 0;
        else gState.texEnvMode[u] = 0;
    } else if (pname == GL_COMBINE_RGB_ARB) {
        if (param == GL_DOT3_RGB_ARB || param == GL_DOT3_RGBA_ARB) gState.texEnvMode[u] = 3;
        else if (param == GL_INTERPOLATE_ARB) gState.texEnvMode[u] = 4;
        else if (param == GL_REPLACE) gState.texEnvMode[u] = 1;
        else if (param == GL_ADD || param == GL_ADD_SIGNED_ARB) gState.texEnvMode[u] = 2;
        else gState.texEnvMode[u] = 0;
    }
}

void glTexEnvfv(GLenum target, GLenum pname, const GLfloat* params) {
    if (target != GL_TEXTURE_ENV || !params) return;
    int u = gState.activeTexUnit;
    if (u < 0 || u >= kMaxTexUnits) return;
    if (pname == GL_TEXTURE_ENV_COLOR) {
        std::memcpy(gState.texEnvColor[u], params, sizeof(float) * 4);
    }
}

void glShadeModel(GLenum mode) { (void)mode; }

void glPushAttrib(GLbitfield mask) {
    (void)mask;
    SavedAttribState s;
    s.depthTest = gState.depthTestEnabled ? GL_TRUE : GL_FALSE;
    s.blend = gState.blendEnabled ? GL_TRUE : GL_FALSE;
    s.alphaTest = gState.alphaTestEnabled ? GL_TRUE : GL_FALSE;
    s.scissorTest = gState.scissorTestEnabled ? GL_TRUE : GL_FALSE;
    s.stencilTest = gState.stencilTestEnabled ? GL_TRUE : GL_FALSE;
    s.cullFace = gState.cullFaceEnabled ? GL_TRUE : GL_FALSE;
    s.fog = gState.fogEnabled ? GL_TRUE : GL_FALSE;
    std::memcpy(s.viewport, gState.viewport, sizeof(s.viewport));
    gState.attribStack.push_back(s);
}

void glPopAttrib(void) {
    if (gState.attribStack.empty()) return;
    SavedAttribState s = gState.attribStack.back();
    gState.attribStack.pop_back();
    if (s.depthTest) hplGlesEnable(GL_DEPTH_TEST); else hplGlesDisable(GL_DEPTH_TEST);
    if (s.blend) hplGlesEnable(GL_BLEND); else hplGlesDisable(GL_BLEND);
    gState.alphaTestEnabled = (s.alphaTest != GL_FALSE);
    if (s.scissorTest) hplGlesEnable(GL_SCISSOR_TEST); else hplGlesDisable(GL_SCISSOR_TEST);
    if (s.stencilTest) hplGlesEnable(GL_STENCIL_TEST); else hplGlesDisable(GL_STENCIL_TEST);
    if (s.cullFace) hplGlesEnable(GL_CULL_FACE); else hplGlesDisable(GL_CULL_FACE);
    gState.fogEnabled = (s.fog != GL_FALSE);
    hplGlesViewport(s.viewport[0], s.viewport[1], s.viewport[2], s.viewport[3]);
}

void glClearDepth(GLdouble depth) {
    glClearDepthf((GLfloat)depth);
}

void glDrawBuffer(GLenum mode) {
    GLenum buf = (mode == GL_NONE) ? GL_NONE : GL_BACK;
    glDrawBuffers(1, &buf);
}

void glActiveStencilFaceEXT(GLenum face) { (void)face; }

void glStencilFuncSeparateATI(GLenum frontfunc, GLenum backfunc, GLint ref, GLuint mask) {
    glStencilFuncSeparate(GL_FRONT, frontfunc, ref, mask);
    glStencilFuncSeparate(GL_BACK, backfunc, ref, mask);
}

void glTexImage1D(GLenum target, GLint level, GLint internalformat, GLsizei width,
                  GLint border, GLenum format, GLenum type, const void* pixels) {
    (void)target;
    hplGlesTexImage2D(GL_TEXTURE_2D, level, internalformat, width, 1, border, format, type, pixels);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

GLint gluBuild1DMipmaps(GLenum target, GLint internalFormat, GLsizei width,
                        GLenum format, GLenum type, const void* data) {
    (void)target;
    hplGlesTexImage2D(GL_TEXTURE_2D, 0, internalFormat, width, 1, 0, format, type, data);
    glGenerateMipmap(GL_TEXTURE_2D);
    return 0;
}

GLint gluBuild2DMipmaps(GLenum target, GLint internalFormat, GLsizei width, GLsizei height,
                        GLenum format, GLenum type, const void* data) {
    GLenum mapped = RemapTexTarget(target);
    hplGlesTexImage2D(mapped, 0, internalFormat, width, height, 0, format, type, data);
    glGenerateMipmap(mapped);
    return 0;
}

void glGenQueriesARB(GLsizei n, GLuint* ids) {
    glGenQueries(n, ids);
}
void glDeleteQueriesARB(GLsizei n, const GLuint* ids) {
    glDeleteQueries(n, ids);
}
void glBeginQueryARB(GLenum target, GLuint id) {
    (void)target;
    if (id) glBeginQuery(GL_ANY_SAMPLES_PASSED, id);
}
void glEndQueryARB(GLenum target) {
    (void)target;
    glEndQuery(GL_ANY_SAMPLES_PASSED);
}
void glGetQueryObjectivARB(GLuint id, GLenum pname, GLint* params) {
    if (!params) return;
    if (!id) { *params = 1; return; }
    GLuint val = 0;
    GLenum esPname = (pname == GL_QUERY_RESULT_AVAILABLE_ARB) ? GL_QUERY_RESULT_AVAILABLE : GL_QUERY_RESULT;
    glGetQueryObjectuiv(id, esPname, &val);
    *params = (GLint)val;
}

GLuint glGenFragmentShadersATI(GLuint range) { (void)range; return 0; }
void glDeleteFragmentShaderATI(GLuint id) { (void)id; }
void glBindFragmentShaderATI(GLuint id) { (void)id; }
void glBeginFragmentShaderATI(void) {}
void glEndFragmentShaderATI(void) {}
void glSampleMapATI(GLuint dst, GLuint interp, GLenum swizzle) { (void)dst; (void)interp; (void)swizzle; }
void glSetFragmentShaderConstantATI(GLuint dst, const GLfloat* value) { (void)dst; (void)value; }
void glColorFragmentOp2ATI(GLenum op, GLuint dst, GLuint dstMask, GLuint dstMod,
                           GLuint arg1, GLuint arg1Rep, GLuint arg1Mod,
                           GLuint arg2, GLuint arg2Rep, GLuint arg2Mod) {
    (void)op; (void)dst; (void)dstMask; (void)dstMod;
    (void)arg1; (void)arg1Rep; (void)arg1Mod; (void)arg2; (void)arg2Rep; (void)arg2Mod;
}
void glAlphaFragmentOp2ATI(GLenum op, GLuint dst, GLuint dstMod,
                           GLuint arg1, GLuint arg1Rep, GLuint arg1Mod,
                           GLuint arg2, GLuint arg2Rep, GLuint arg2Mod) {
    (void)op; (void)dst; (void)dstMod;
    (void)arg1; (void)arg1Rep; (void)arg1Mod; (void)arg2; (void)arg2Rep; (void)arg2Mod;
}

void hplGlesEnable(GLenum cap) {
    switch (cap) {
        case GL_TEXTURE_1D:
        case GL_TEXTURE_2D:
        case GL_TEXTURE_3D:
        case GL_TEXTURE_CUBE_MAP:
        case GL_TEXTURE_RECTANGLE_ARB:
            if (gState.activeTexUnit >= 0 && gState.activeTexUnit < kMaxTexUnits)
                gState.texEnabled[gState.activeTexUnit] = true;
            return;
        case GL_ALPHA_TEST: gState.alphaTestEnabled = true; return;
        case GL_CLIP_PLANE0: gState.clipPlaneEnabled = true; return;
        case GL_FOG: gState.fogEnabled = true; return;
        case GL_MULTISAMPLE_ARB:
        case GL_STENCIL_TEST_TWO_SIDE_EXT:
            return;
        case GL_DEPTH_TEST: gState.depthTestEnabled = true; break;
        case GL_BLEND: gState.blendEnabled = true; break;
        case GL_SCISSOR_TEST: gState.scissorTestEnabled = true; break;
        case GL_STENCIL_TEST: gState.stencilTestEnabled = true; break;
        case GL_CULL_FACE: gState.cullFaceEnabled = true; break;
        default: break;
    }
    glEnable(cap);
}

void hplGlesDisable(GLenum cap) {
    switch (cap) {
        case GL_TEXTURE_1D:
        case GL_TEXTURE_2D:
        case GL_TEXTURE_3D:
        case GL_TEXTURE_CUBE_MAP:
        case GL_TEXTURE_RECTANGLE_ARB:
            if (gState.activeTexUnit >= 0 && gState.activeTexUnit < kMaxTexUnits)
                gState.texEnabled[gState.activeTexUnit] = false;
            return;
        case GL_ALPHA_TEST: gState.alphaTestEnabled = false; return;
        case GL_CLIP_PLANE0: gState.clipPlaneEnabled = false; return;
        case GL_FOG: gState.fogEnabled = false; return;
        case GL_MULTISAMPLE_ARB:
        case GL_STENCIL_TEST_TWO_SIDE_EXT:
            return;
        case GL_DEPTH_TEST: gState.depthTestEnabled = false; break;
        case GL_BLEND: gState.blendEnabled = false; break;
        case GL_SCISSOR_TEST: gState.scissorTestEnabled = false; break;
        case GL_STENCIL_TEST: gState.stencilTestEnabled = false; break;
        case GL_CULL_FACE: gState.cullFaceEnabled = false; break;
        default: break;
    }
    glDisable(cap);
}

void hplGlesActiveTexture(GLenum texture) {
    int unit = (int)(texture - GL_TEXTURE0);
    if (unit >= 0 && unit < kMaxTexUnits) gState.activeTexUnit = unit;
    glActiveTexture(texture);
}

void hplGlesBindTexture(GLenum target, GLuint texture) {
    GLenum mapped = RemapTexTarget(target);
    if (mapped == GL_TEXTURE_2D && gState.activeTexUnit >= 0 && gState.activeTexUnit < kMaxTexUnits) {
        gState.boundTex2D[gState.activeTexUnit] = texture;
    }
    glBindTexture(mapped, texture);
}

void hplGlesDeleteTextures(GLsizei n, const GLuint* textures) {
    if (textures) {
        for (GLsizei i = 0; i < n; ++i) {
            gState.texInfos.erase(textures[i]);
        }
    }
    glDeleteTextures(n, textures);
}

void hplGlesTexImage2D(GLenum target, GLint level, GLint internalformat,
                       GLsizei width, GLsizei height, GLint border,
                       GLenum format, GLenum type, const void* pixels) {
    GLenum mapped = RemapTexTarget(target);
    GLint outInternal = internalformat;
    GLenum outFormat = format;
    bool swapRB = false;
    SanitizeTexFormats(internalformat, format, type, outInternal, outFormat, swapRB);

    if (level == 0 && mapped == GL_TEXTURE_2D && gState.activeTexUnit >= 0 && gState.activeTexUnit < kMaxTexUnits) {
        GLuint id = gState.boundTex2D[gState.activeTexUnit];
        if (id != 0) gState.texInfos[id] = TexInfo(width, height, target == GL_TEXTURE_RECTANGLE_ARB);
    }

    if (swapRB && pixels && type == GL_UNSIGNED_BYTE) {
        std::vector<unsigned char> swizzled;
        SwizzleRB(pixels, swizzled, width, height, (outFormat == GL_RGBA) ? 4 : 3);
        glTexImage2D(mapped, level, outInternal, width, height, 0, outFormat, type, &swizzled[0]);
    } else {
        glTexImage2D(mapped, level, outInternal, width, height, 0, outFormat, type, pixels);
    }
}

void hplGlesTexSubImage2D(GLenum target, GLint level, GLint xoffset, GLint yoffset,
                          GLsizei width, GLsizei height, GLenum format, GLenum type,
                          const void* pixels) {
    GLenum mapped = RemapTexTarget(target);
    GLint dummy = GL_RGBA;
    GLenum outFormat = format;
    bool swapRB = false;
    SanitizeTexFormats((GLint)format, format, type, dummy, outFormat, swapRB);

    if (swapRB && pixels && type == GL_UNSIGNED_BYTE) {
        std::vector<unsigned char> swizzled;
        SwizzleRB(pixels, swizzled, width, height, (outFormat == GL_RGBA) ? 4 : 3);
        glTexSubImage2D(mapped, level, xoffset, yoffset, width, height, outFormat, type, &swizzled[0]);
    } else {
        glTexSubImage2D(mapped, level, xoffset, yoffset, width, height, outFormat, type, pixels);
    }
}

void hplGlesCopyTexImage2D(GLenum target, GLint level, GLenum internalformat,
                           GLint x, GLint y, GLsizei width, GLsizei height, GLint border) {
    GLenum mapped = RemapTexTarget(target);
    GLenum fmt = (internalformat == GL_RGB || internalformat == 3) ? GL_RGB : GL_RGBA;
    if (level == 0 && mapped == GL_TEXTURE_2D && gState.activeTexUnit >= 0 && gState.activeTexUnit < kMaxTexUnits) {
        GLuint id = gState.boundTex2D[gState.activeTexUnit];
        if (id != 0) gState.texInfos[id] = TexInfo(width, height, target == GL_TEXTURE_RECTANGLE_ARB);
    }
    glCopyTexImage2D(mapped, level, fmt, x, y, width, height, 0);
}

void hplGlesCopyTexSubImage2D(GLenum target, GLint level, GLint xoffset, GLint yoffset,
                              GLint x, GLint y, GLsizei width, GLsizei height) {
    GLenum mapped = RemapTexTarget(target);
    glCopyTexSubImage2D(mapped, level, xoffset, yoffset, x, y, width, height);
}

void hplGlesTexParameteri(GLenum target, GLenum pname, GLint param) {
    GLenum mapped = RemapTexTarget(target);
    if (pname == GL_TEXTURE_WRAP_S || pname == GL_TEXTURE_WRAP_T || pname == GL_TEXTURE_WRAP_R) {
        param = RemapWrapParam(param);
    }
    glTexParameteri(mapped, pname, param);
}

void hplGlesTexParameterf(GLenum target, GLenum pname, GLfloat param) {
    if (pname == GL_TEXTURE_MAX_ANISOTROPY_EXT) return;
    GLenum mapped = RemapTexTarget(target);
    glTexParameterf(mapped, pname, param);
}

void hplGlesGetFloatv(GLenum pname, GLfloat* params) {
    if (!params) return;
    if (pname == GL_MODELVIEW_MATRIX) {
        std::memcpy(params, gState.modelview.current().m, sizeof(float) * 16);
        return;
    }
    if (pname == GL_PROJECTION_MATRIX) {
        std::memcpy(params, gState.projection.current().m, sizeof(float) * 16);
        return;
    }
    if (pname == GL_TEXTURE_MATRIX) {
        int u = gState.activeTexUnit < kMaxTexUnits ? gState.activeTexUnit : 0;
        std::memcpy(params, gState.texture[u].current().m, sizeof(float) * 16);
        return;
    }
    if (pname == GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT) {
        *params = 1.0f;
        return;
    }
    glGetFloatv(pname, params);
}

void hplGlesGetIntegerv(GLenum pname, GLint* params) {
    if (!params) return;
    if (pname == GL_MAX_TEXTURE_COORDS_ARB) {
        *params = 4;
        return;
    }
    if (pname == GL_MAX_TEXTURE_IMAGE_UNITS_ARB) {
        glGetIntegerv(GL_MAX_TEXTURE_IMAGE_UNITS, params);
        return;
    }
    if (pname == GL_CURRENT_PROGRAM) {
        *params = (GLint)gState.userProgram;
        return;
    }
    glGetIntegerv(pname, params);
}

void hplGlesHint(GLenum target, GLenum mode) {
    if (target == GL_PERSPECTIVE_CORRECTION_HINT) return;
    glHint(target, mode);
}

void hplGlesShaderSource(GLuint shader, GLsizei count, const GLchar* const* string, const GLint* length) {
    if (count <= 0 || !string) return;
    std::string combined;
    for (GLsizei i = 0; i < count; ++i) {
        if (!string[i]) continue;
        if (length && length[i] >= 0) combined.append(string[i], (size_t)length[i]);
        else combined.append(string[i]);
    }
    GLint type = GL_VERTEX_SHADER;
    glGetShaderiv(shader, GL_SHADER_TYPE, &type);
    std::string translated = TranslateGLSLToES(combined, (GLenum)type);
    const GLchar* text = translated.c_str();
    const GLint len = (GLint)translated.size();
    glShaderSource(shader, 1, &text, &len);
}

void hplGlesLinkProgram(GLuint program) {
    glBindAttribLocation(program, 0, "a_Position");
    glBindAttribLocation(program, 1, "a_Normal");
    glBindAttribLocation(program, 2, "a_Color");
    glBindAttribLocation(program, 3, "a_TexCoord0");
    glBindAttribLocation(program, 4, "a_TexCoord1");
    glBindAttribLocation(program, 5, "a_TexCoord2");
    glBindAttribLocation(program, 6, "a_TexCoord3");
    glLinkProgram(program);
}

void hplGlesUseProgram(GLuint program) {
    gState.userProgram = program;
    if (program != 0) {
        glUseProgram(program);
    }
}

void hplGlesDrawElements(GLenum mode, GLsizei count, GLenum type, const void* indices) {
    if (count <= 0) return;
    PrepareDrawProgram();

    if (mode == GL_QUADS) {
        GLint elemBuf = 0;
        glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &elemBuf);
        const GLsizei numQuads = count / 4;
        if (numQuads <= 0) return;
        gState.quadTriIndices.resize((size_t)numQuads * 6);
        if (elemBuf == 0 && indices != NULL) {
            if (type == GL_UNSIGNED_INT) {
                const GLuint* src = static_cast<const GLuint*>(indices);
                for (GLsizei q = 0; q < numQuads; ++q) {
                    gState.quadTriIndices[q * 6 + 0] = src[q * 4 + 0];
                    gState.quadTriIndices[q * 6 + 1] = src[q * 4 + 1];
                    gState.quadTriIndices[q * 6 + 2] = src[q * 4 + 2];
                    gState.quadTriIndices[q * 6 + 3] = src[q * 4 + 0];
                    gState.quadTriIndices[q * 6 + 4] = src[q * 4 + 2];
                    gState.quadTriIndices[q * 6 + 5] = src[q * 4 + 3];
                }
            } else {
                const GLushort* src = static_cast<const GLushort*>(indices);
                for (GLsizei q = 0; q < numQuads; ++q) {
                    gState.quadTriIndices[q * 6 + 0] = src[q * 4 + 0];
                    gState.quadTriIndices[q * 6 + 1] = src[q * 4 + 1];
                    gState.quadTriIndices[q * 6 + 2] = src[q * 4 + 2];
                    gState.quadTriIndices[q * 6 + 3] = src[q * 4 + 0];
                    gState.quadTriIndices[q * 6 + 4] = src[q * 4 + 2];
                    gState.quadTriIndices[q * 6 + 5] = src[q * 4 + 3];
                }
            }
            glDrawElements(GL_TRIANGLES, numQuads * 6, GL_UNSIGNED_INT, &gState.quadTriIndices[0]);
            return;
        }
    }

    glDrawElements(mode, count, type, indices);
}

void hplGlesViewport(GLint x, GLint y, GLsizei width, GLsizei height) {
    gState.viewport[0] = x;
    gState.viewport[1] = y;
    gState.viewport[2] = width;
    gState.viewport[3] = height;
    glViewport(x, y, width, height);
}

} // extern "C"

#endif