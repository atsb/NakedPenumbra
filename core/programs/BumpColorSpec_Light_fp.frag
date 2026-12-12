#version 120
// Auto-translated from the supplied HPL1 Cg shader; texture-unit suffixes preserve TEXUNIT semantics.
varying vec4 hplColor0;
varying vec4 hplTexCoord0;
varying vec4 hplTexCoord1;
varying vec4 hplTexCoord2;
uniform sampler1D falloffMapU3;
uniform sampler2D diffuseMapU0;
uniform sampler2D normalMapU1;
uniform sampler2D specularMapU6;
uniform samplerCube normalCubeMapU2;
void main() {
    vec4 pos = gl_FragCoord;
    vec4 lightColor = hplColor0;
    vec3 uv = hplTexCoord0.xyz;
    vec3 lightDir = hplTexCoord1.xyz;
    vec3 halfVec = hplTexCoord2.xyz;
    vec4 oColor = vec4(0.0);
float attenuation = texture1D(falloffMapU3, dot(lightDir,lightDir)).x;

	vec3 bumpVec = texture2D(normalMapU1, (uv).xy).xyz;
	bumpVec.xyz =	(2*bumpVec.xyz)-1;

	lightDir =	normalize(lightDir);
	halfVec =	normalize(halfVec);
	
	float specular = clamp(dot(halfVec, bumpVec.xyz), 0.0, 1.0);
	specular = pow(specular, 16) * lightColor.w;
	
	oColor.xyz =	texture2D(diffuseMapU0, (uv).xy).xyz * lightColor.xyz * dot(lightDir, bumpVec.xyz) 
					+ (specular * texture2D(specularMapU6, (uv).xy).xyz);
	oColor.xyz *= attenuation;
    gl_FragColor = oColor;
}
