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
void main() {
    vec4 position = gl_Vertex;
    vec3 color = gl_Color.rgb;
    vec2 uv0 = gl_MultiTexCoord0.xy;
    vec2 uv1 = gl_MultiTexCoord1.xy;
    vec4 oPosition = vec4(0.0);
    vec3 oColor = vec3(0.0);
    vec2 oUv0 = vec2(0.0);
    vec2 oUv1 = vec2(0.0);
oPosition = (worldViewProj * position);
	oColor = color;
		 	
	oUv0 = uv0;
	oUv1 = uv1;
    gl_Position = oPosition;
    hplColor0 = vec4(oColor, 1.0);
    hplTexCoord0 = vec4(oUv0, 0.0, 1.0);
    hplTexCoord1 = vec4(oUv1, 0.0, 1.0);
    hplTexCoord2 = gl_MultiTexCoord2;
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
