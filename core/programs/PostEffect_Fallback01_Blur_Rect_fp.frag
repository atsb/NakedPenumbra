#version 120
#extension GL_ARB_texture_rectangle : enable
// Auto-translated from the supplied HPL1 Cg shader; texture-unit suffixes preserve TEXUNIT semantics.
varying vec4 hplColor0;
varying vec4 hplTexCoord0;
varying vec4 hplTexCoord1;
varying vec4 hplTexCoord2;
varying vec4 hplTexCoord3;
uniform sampler2DRect texture0U0;
uniform sampler2DRect texture1U1;
uniform sampler2DRect texture2U2;
void main() {
    vec4 pos = gl_FragCoord;
    vec4 color = hplColor0;
    vec3 uv0 = hplTexCoord0.xyz;
    vec3 uv1 = hplTexCoord1.xyz;
    vec3 uv2 = hplTexCoord2.xyz;
    vec3 uv3 = hplTexCoord3.xyz;
    vec4 oColor = vec4(0.0);
vec4 col1 = texture2DRect(texture0U0, ((uv0 + uv1)/2).xy) * 0.3;
	vec4 col3 = texture2DRect(texture1U1, ((uv2 + uv3)/2).xy) * 0.3;		
	
	vec4 col2 = texture2DRect(texture2U2, ((uv0 + uv2)/2).xy) * 0.4;
	
	
	oColor = col1 + col2 + col3;
    gl_FragColor = oColor;
}
