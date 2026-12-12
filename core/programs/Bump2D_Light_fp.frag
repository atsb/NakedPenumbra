#version 120
// Auto-translated from the supplied HPL1 Cg shader; texture-unit suffixes preserve TEXUNIT semantics.
varying vec4 hplColor0;
varying vec4 hplTexCoord0;
varying vec4 hplTexCoord1;
varying vec4 hplTexCoord2;
uniform sampler2D LightMapU1;
uniform sampler2D NormalMapU0;
void main() {
    vec4 pos = gl_FragCoord;
    vec4 color = hplColor0;
    vec3 uv = hplTexCoord0.xyz;
    vec3 LightDir = hplTexCoord1.xyz;
    vec2 ScreenPos = hplTexCoord2.xy;
    vec4 oColor = vec4(0.0);
vec4 BumpVec = (1 - 2*texture2D(NormalMapU0, (uv).xy));
	
	vec4 LightCol = texture2D(LightMapU1, ScreenPos);
	
	float Diffuse = dot(LightDir,BumpVec.xyz)*LightCol.x;
	
	oColor.xyz = Diffuse*color.xyz;
    gl_FragColor = oColor;
}
