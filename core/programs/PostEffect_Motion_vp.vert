#version 120
// Auto-translated from the supplied HPL1 Cg shader; texture-unit suffixes preserve TEXUNIT semantics.
varying vec4 hplColor0;
varying vec4 hplTex0;
varying vec4 hplTex1;
varying vec4 hplTexCoord0;
varying vec4 hplTexCoord1;
varying vec4 hplTexCoord2;
varying vec4 hplTexCoord3;
uniform float blurScale;
uniform mat4 modelView;
uniform mat4 prevModelView;
uniform mat4 prevWorldViewProj;
uniform mat4 worldViewProj;
void main() {
    vec4 position = gl_Vertex;
    vec3 normal = gl_Normal;
    vec3 color = gl_Color.rgb;
    vec4 oPosition = vec4(0.0);
    vec3 oColor = vec3(0.0);
    vec4 oVtxPos = vec4(0.0);
    vec4 oPrevVtxPos = vec4(0.0);
vec4 pos =		(modelView * position);
	vec4 prevPos =	(prevModelView * position);
	
	
	vec3 eyeNormal = (mat3(modelView) * normal);

	
	vec3 motionVector = pos.xyz - prevPos.xyz;

	
	pos = (worldViewProj * position);
	prevPos = (prevWorldViewProj * position);

	
	prevPos = mix(pos, prevPos, blurScale);

	
	
	
	
	oPosition = pos;
	
	
	
	
	
	
	
	
	oVtxPos = pos;
	oPrevVtxPos = prevPos;
	
	
	
	
	oColor = vec3(0.5);
    gl_Position = oPosition;
    hplColor0 = vec4(oColor, 1.0);
    hplTex0 = oVtxPos;
    hplTex1 = oPrevVtxPos;
    hplTexCoord0 = gl_MultiTexCoord0;
    hplTexCoord1 = gl_MultiTexCoord1;
    hplTexCoord2 = gl_MultiTexCoord2;
    hplTexCoord3 = gl_MultiTexCoord3;

    // Preserve original Cg COLOR/TEXCOORD semantics for fixed-function passes.
    gl_FrontColor = hplColor0;
    gl_TexCoord[0] = hplTexCoord0;
    gl_TexCoord[1] = hplTexCoord1;
    gl_TexCoord[2] = hplTexCoord2;
    gl_TexCoord[3] = hplTexCoord3;
}
