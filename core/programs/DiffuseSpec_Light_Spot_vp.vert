#version 120
// Auto-translated from the supplied HPL1 Cg shader; texture-unit suffixes preserve TEXUNIT semantics.
varying vec4 hplColor0;
varying vec4 hplTex0;
varying vec4 hplTex1;
varying vec4 hplTexCoord0;
varying vec4 hplTexCoord1;
varying vec4 hplTexCoord2;
varying vec4 hplTexCoord3;
uniform mat4 spotViewProj;
uniform mat4 worldViewProj;
uniform vec3 EyePos;
uniform vec3 LightDirMul;
uniform vec3 LightPos;
uniform vec4 LightColor;
void main() {
    vec4 position = gl_Vertex;
    vec3 normal = gl_Normal;
    vec3 uv = gl_MultiTexCoord0.xyz;
    vec4 tangent = gl_MultiTexCoord1;
    vec4 oPosition = vec4(0.0);
    vec4 oLightColor = vec4(0.0);
    vec3 oUv = vec3(0.0);
    vec3 oLightDir = vec3(0.0);
    vec3 oHalfVec = vec3(0.0);
    vec4 oSpotlightUv = vec4(0.0);
oPosition = (worldViewProj * position);

	oUv = uv;

	oSpotlightUv = (spotViewProj * position);
			
	vec3 lightDir = LightPos - position.xyz;
	oLightDir = lightDir * LightDirMul;

	
	vec3 binormal = cross(normal,tangent.xyz)*tangent.w;
	mat3 rotation = transpose(mat3(tangent.xyz, binormal, normal));
		
	
	oLightDir = (rotation * oLightDir);

	
	oHalfVec = normalize(EyePos - position.xyz);
	
    oHalfVec = (rotation * oHalfVec);
	oHalfVec = normalize(oLightDir)+oHalfVec;
	
    oLightColor = LightColor;
    gl_Position = oPosition;
    hplColor0 = oLightColor;
    hplTexCoord0 = vec4(oUv, 1.0);
    hplTexCoord1 = vec4(oLightDir, 1.0);
    hplTexCoord2 = vec4(oHalfVec, 1.0);
    hplTexCoord3 = oSpotlightUv;
    hplTex0 = gl_MultiTexCoord0;
    hplTex1 = gl_MultiTexCoord1;

    // Preserve original Cg COLOR/TEXCOORD semantics for fixed-function passes.
    gl_FrontColor = hplColor0;
    gl_TexCoord[0] = hplTexCoord0;
    gl_TexCoord[1] = hplTexCoord1;
    gl_TexCoord[2] = hplTexCoord2;
    gl_TexCoord[3] = hplTexCoord3;
}
