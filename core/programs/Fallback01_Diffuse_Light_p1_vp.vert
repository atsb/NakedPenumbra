#version 120
// Auto-translated from the supplied HPL1 Cg shader; texture-unit suffixes preserve TEXUNIT semantics.
varying vec4 hplColor0;
varying vec4 hplTex0;
varying vec4 hplTex1;
varying vec4 hplTexCoord0;
varying vec4 hplTexCoord1;
varying vec4 hplTexCoord2;
varying vec4 hplTexCoord3;
uniform mat4 worldViewProj;
uniform vec3 LightDirMul;
uniform vec3 LightPos;
uniform vec4 LightColor;
void main() {
    vec4 position = gl_Vertex;
    vec3 normal = gl_Normal;
    vec3 uv = gl_MultiTexCoord0.xyz;
    vec4 tangent = gl_MultiTexCoord1;
    vec4 oPosition = vec4(0.0);
    vec4 oColor = vec4(0.0);
    vec3 oLightDir = vec3(0.0);
    vec3 oUV = vec3(0.0);
    vec3 oLightPos = vec3(0.0);
oPosition = (worldViewProj * position);

	oUV = uv;

	vec3 lightDir = LightPos - position.xyz;
	oLightDir = lightDir * LightDirMul;
	oLightPos = oLightDir *0.5 + 0.5;

	
	vec3 binormal = cross(normal,tangent.xyz)*tangent.w;
	mat3 rotation = transpose(mat3(tangent.xyz, binormal, normal));
	
	
	oLightDir = (rotation * oLightDir);
	
    oColor = vec4(1.0);
    gl_Position = oPosition;
    hplColor0 = oColor;
    hplTexCoord0 = vec4(oLightDir, 1.0);
    hplTexCoord1 = vec4(oUV, 1.0);
    hplTexCoord2 = vec4(oLightPos, 1.0);
    hplTexCoord3 = gl_MultiTexCoord3;
    hplTex0 = gl_MultiTexCoord0;
    hplTex1 = gl_MultiTexCoord1;

    // Preserve original Cg COLOR/TEXCOORD semantics for fixed-function passes.
    gl_FrontColor = hplColor0;
    gl_TexCoord[0] = hplTexCoord0;
    gl_TexCoord[1] = hplTexCoord1;
    gl_TexCoord[2] = hplTexCoord2;
    gl_TexCoord[3] = hplTexCoord3;
}
