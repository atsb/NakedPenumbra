#version 120
#extension GL_ARB_texture_rectangle : enable
// Auto-translated from the supplied HPL1 Cg shader; texture-unit suffixes preserve TEXUNIT semantics.
varying vec4 hplColor0;
varying vec4 hplTexCoord0;
uniform float maxBlur;
uniform sampler2D blurMapU1;
uniform sampler2DRect screenMapU0;
uniform vec2 screenSize;
uniform vec3 planes;
void main() {
    vec4 inPos = gl_FragCoord;
    float inDepth = hplTexCoord0.x;
    vec4 oColor = vec4(0.0);
float blur =0;
	
	if(inDepth < planes.y)
	{
		blur = (planes.y - inDepth) / (planes.y - planes.x);
	}
	else
	{
		blur = (inDepth - planes.y) / (planes.z - planes.y);
	}
	
	blur = clamp(blur,0,maxBlur);
	
	oColor = texture2DRect(screenMapU0, inPos.xy) * (1-blur) + texture2D(blurMapU1, inPos.xy/screenSize) *blur;
    gl_FragColor = oColor;
}
