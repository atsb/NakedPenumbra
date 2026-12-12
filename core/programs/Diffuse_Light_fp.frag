#version 120
// Auto-translated from the supplied HPL1 Cg shader; texture-unit suffixes preserve TEXUNIT semantics.
varying vec4 hplColor0;
varying vec4 hplTexCoord0;
varying vec4 hplTexCoord1;
uniform sampler1D falloffMapU3;
uniform sampler2D diffuseMapU0;
uniform samplerCube normalCubeMapU2;
void main() {
    vec4 pos = gl_FragCoord;
    vec4 lightColor = hplColor0;
    vec3 uv = hplTexCoord0.xyz;
    vec3 lightDir = hplTexCoord1.xyz;
    vec4 oColor = vec4(0.0);
float attenuation = texture1D(falloffMapU3, dot(lightDir,lightDir)).x;
	
	lightDir = (2*textureCube(normalCubeMapU2, lightDir)-1).xyz;

	oColor.xyz = attenuation * texture2D(diffuseMapU0, (uv).xy).xyz * lightColor.xyz * dot(lightDir, vec3(0,0,1));
	oColor.w =0;
    gl_FragColor = oColor;
}
