#version 120
// Auto-translated from the supplied HPL1 Cg shader; texture-unit suffixes preserve TEXUNIT semantics.
varying vec4 hplColor0;
varying vec4 hplTexCoord0;
varying vec4 hplTexCoord1;
uniform sampler1D falloffMapU3;
uniform sampler2D diffuseMapU0;
uniform sampler2D normalMapU1;
uniform samplerCube normalCubeMapU2;
void main() {
    vec4 pos = gl_FragCoord;
    vec4 lightColor = hplColor0;
    vec3 uv = hplTexCoord0.xyz;
    vec3 lightDir = hplTexCoord1.xyz;
    vec4 oColor = vec4(0.0);
float attenuation = texture1D(falloffMapU3, dot(lightDir,lightDir)).x;
	
	vec4 bumpVec = (2*texture2D(normalMapU1, (uv).xy)-1);
	vec4 lightVec = (2*textureCube(normalCubeMapU2, lightDir)-1);
	
	oColor.xyz = texture2D(diffuseMapU0, (uv).xy).xyz * lightColor.xyz * attenuation * dot(lightVec.xyz,bumpVec.xyz);
	
	oColor.w =0;
    gl_FragColor = oColor;
}
