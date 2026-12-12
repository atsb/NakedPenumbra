#version 120
// Auto-translated from the supplied HPL1 Cg shader; texture-unit suffixes preserve TEXUNIT semantics.
varying vec4 hplColor0;
varying vec4 hplTexCoord0;
varying vec4 hplTexCoord1;
varying vec4 hplTexCoord2;
varying vec4 hplTexCoord3;
uniform sampler2D LightMapU1;
uniform sampler2D NormalMapU0;
void main() {
    vec4 pos = gl_FragCoord;
    vec4 color = hplColor0;
    vec3 uv = hplTexCoord0.xyz;
    vec3 LightDir = hplTexCoord1.xyz;
    vec3 HalfVec = hplTexCoord2.xyz;
    vec2 ScreenPos = hplTexCoord3.xy;
    vec4 oColor = vec4(0.0);
vec4 BumpVec = (1 - 2*texture2D(NormalMapU0, (uv).xy));
	
	vec4 LightCol = texture2D(LightMapU1, ScreenPos);
	
	BumpVec.xyz = normalize(BumpVec.xyz);
	float Diffuse = dot(normalize(LightDir),BumpVec.xyz)*LightCol.x;

	float Specular = dot(normalize(HalfVec), BumpVec.xyz);
    Specular = pow(Specular, 24)*BumpVec.w*color.w;

	oColor.xyz = Diffuse*color.xyz;
	oColor.w = Specular*LightCol.x;
    gl_FragColor = oColor;
}
