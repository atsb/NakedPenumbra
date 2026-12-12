#version 120
// Auto-translated from the supplied HPL1 Cg shader; texture-unit suffixes preserve TEXUNIT semantics.
varying vec4 hplColor0;
varying vec4 hplTexCoord0;
varying vec4 hplTexCoord1;
varying vec4 hplTexCoord2;
uniform sampler1D falloffMapU0;
uniform sampler1D spotNegRejectMapU1;
void main() {
    vec4 pos = gl_FragCoord;
    vec4 lightColor = hplColor0;
    vec3 uv = hplTexCoord0.xyz;
    vec3 lightDir = hplTexCoord1.xyz;
    vec3 spotlightUv = hplTexCoord2.xyz;
    // Original Cg fragment inputs declare spotlightUv as float3 on TEXCOORD2/3.
    // Keep that exact 3-component projective-coordinate contract in every material variant.
    vec4 oColor = vec4(0.0);
float  attenuation =	texture1D(falloffMapU0, dot(lightDir,lightDir)).x;
	float rejectNeg =	texture1D(spotNegRejectMapU1, spotlightUv.z + 0.5).x;

	oColor.w =	attenuation * rejectNeg;
	oColor.xyz = vec3(0.0);
    gl_FragColor = oColor;
}
