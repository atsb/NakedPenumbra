#version 120
#extension GL_ARB_texture_rectangle : enable
// Auto-translated from the supplied HPL1 Cg shader; texture-unit suffixes preserve TEXUNIT semantics.
varying vec4 hplColor0;
varying vec4 hplTexCoord0;
varying vec4 hplTexCoord1;
uniform sampler2D blurTexU0;
uniform sampler2DRect screenTexU1;
void main() {
    vec4 pos = gl_FragCoord;
    vec4 color = hplColor0;
    vec3 uv0 = hplTexCoord0.xyz;
    vec3 uv1 = hplTexCoord1.xyz;
    vec4 oColor = vec4(0.0);
vec4 blurCol = texture2D(blurTexU0, (uv0).xy);
	vec4 screenCol = texture2DRect(screenTexU1, (uv1).xy);
	
	
	
	
	blurCol *= blurCol; 
	oColor.xyz = blurCol.xyz * dot(blurCol.xyz,vec3(0.3, 0.58, 0.12)) + screenCol.xyz;
    /* Alpha is masked during the composite to preserve the destination alpha,
       matching the Cg shader's RGB-only output assignment. */
    gl_FragColor = vec4(oColor.rgb, 1.0);
}
