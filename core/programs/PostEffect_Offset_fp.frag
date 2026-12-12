#version 120
// Auto-translated from the supplied HPL1 Cg shader; texture-unit suffixes preserve TEXUNIT semantics.
varying vec4 hplColor0;
varying vec4 hplTexCoord0;
uniform sampler2D ScreenBufferU0;
void main() {
    vec4 pos = gl_FragCoord;
    vec3 uv = hplTexCoord0.xyz;
    vec4 oColor = vec4(0.0);
vec4 Col = texture2D(ScreenBufferU0, (uv).xy);
	
	oColor = Col;
    gl_FragColor = oColor;
}
