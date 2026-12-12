#version 120
// Auto-translated from the supplied HPL1 Cg shader; texture-unit suffixes preserve TEXUNIT semantics.
varying vec4 hplColor0;
varying vec4 hplTex0;
varying vec4 hplTex1;
varying vec4 hplTexCoord0;
varying vec4 hplTexCoord1;
varying vec4 hplTexCoord2;
varying vec4 hplTexCoord3;
uniform float timeCount;
uniform mat4 worldViewProj;
void main() {
    vec4 position = gl_Vertex;
    vec3 color = gl_Color.rgb;
    vec3 uv = gl_MultiTexCoord0.xyz;
    vec4 oPosition = vec4(0.0);
    vec3 oColor = vec3(0.0);
    vec3 oUv = vec3(0.0);
float amp = 0.04;
	float freq = 15;
	float speed = 3;

	oPosition = (worldViewProj * position);
	oPosition.y += sin(timeCount*speed + (position.x)*freq)*amp;
	oPosition.y += sin(timeCount*speed + (position.z)*freq)*amp;

	oColor = color;
		 	
	oUv = uv;
    gl_Position = oPosition;
    hplColor0 = vec4(oColor, 1.0);
    hplTexCoord0 = vec4(oUv, 1.0);
    hplTexCoord1 = gl_MultiTexCoord1;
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
