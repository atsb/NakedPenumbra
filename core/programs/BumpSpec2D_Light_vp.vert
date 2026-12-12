#version 120
// Auto-translated from the supplied HPL1 Cg shader; texture-unit suffixes preserve TEXUNIT semantics.
varying vec4 hplColor0;
varying vec4 hplTex0;
varying vec4 hplTex1;
varying vec4 hplTexCoord0;
varying vec4 hplTexCoord1;
varying vec4 hplTexCoord2;
varying vec4 hplTexCoord3;
uniform float LightRadius;
uniform mat4 worldViewProj;
uniform vec3 EyePos;
uniform vec3 LightPos;
uniform vec4 LightColor;
void main() {
    vec4 position = gl_Vertex;
    vec3 normal = gl_Normal;
    vec3 uv = gl_MultiTexCoord0.xyz;
    vec4 oPosition = vec4(0.0);
    vec4 oColor = vec4(0.0);
    vec3 oUv = vec3(0.0);
    vec3 oLightDir = vec3(0.0);
    vec3 oHalfVec = vec3(0.0);
    vec2 oScreenPos = vec2(0.0);
vec3 L;
	
	
	oLightDir.xy = position.xy - LightPos.xy;
	
	oScreenPos = (oLightDir.xy + (LightRadius) )/ (LightRadius*2);

	
	vec2 TempLight = oLightDir.xy;
	oLightDir.x = normal.x*TempLight.x + normal.y*TempLight.y;
	oLightDir.y = normal.x*TempLight.y - normal.y*TempLight.x;
	oLightDir.x *= normal.z/abs(normal.z);
	oLightDir.y *= abs(normal.z)-2;

	oLightDir.z = -LightPos.z;
	oLightDir = normalize(oLightDir);
	
	
	oHalfVec.xy = position.xy - EyePos.xy;
	oHalfVec.z = -EyePos.y;

    
	vec2 TempHalfVec = oHalfVec.xy;
	oHalfVec.x = normal.x*TempHalfVec.x + normal.y*TempHalfVec.y;
	oHalfVec.y = normal.x*TempHalfVec.y - normal.y*TempHalfVec.x;
	oHalfVec.x *= normal.z/abs(normal.z);
	oHalfVec.y *= abs(normal.z)-2;

	oHalfVec = normalize(oHalfVec);
	oHalfVec = normalize(oHalfVec + oLightDir);

	oPosition = (worldViewProj * position);

	oColor = LightColor;
		 	
	oUv = uv;
    gl_Position = oPosition;
    hplColor0 = oColor;
    hplTexCoord0 = vec4(oUv, 1.0);
    hplTexCoord1 = vec4(oLightDir, 1.0);
    hplTexCoord2 = vec4(oHalfVec, 1.0);
    hplTexCoord3 = vec4(oScreenPos, 0.0, 1.0);
    hplTex0 = gl_MultiTexCoord0;
    hplTex1 = gl_MultiTexCoord1;

    // Preserve original Cg COLOR/TEXCOORD semantics for fixed-function passes.
    gl_FrontColor = hplColor0;
    gl_TexCoord[0] = hplTexCoord0;
    gl_TexCoord[1] = hplTexCoord1;
    gl_TexCoord[2] = hplTexCoord2;
    gl_TexCoord[3] = hplTexCoord3;
}
