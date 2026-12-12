#version 120
// Auto-translated from the supplied HPL1 Cg shader; texture-unit suffixes preserve TEXUNIT semantics.
varying vec4 hplColor0;
varying vec4 hplTexCoord0;
varying vec4 hplTexCoord1;
varying vec4 hplTexCoord2;
varying vec4 hplTexCoord3;
uniform sampler1D falloffMapU3;
uniform sampler1D spotNegRejectMapU5;
uniform sampler2D diffuseMapU0;
uniform sampler2D normalMapU1;
uniform sampler2D specularMapU6;
uniform sampler2D spotlightMapU4;
uniform samplerCube normalCubeMapU2;
void main() {
    vec4 pos = gl_FragCoord;
    vec4 lightColor = hplColor0;
    vec3 uv = hplTexCoord0.xyz;
    vec3 lightDir = hplTexCoord1.xyz;
    vec3 halfVec = hplTexCoord2.xyz;
    vec3 spotlightUv = hplTexCoord3.xyz;
    // Original Cg fragment inputs declare spotlightUv as float3 on TEXCOORD2/3.
    // Keep that exact 3-component projective-coordinate contract in every material variant.
    vec4 oColor = vec4(0.0);
vec3 diffuse =		texture2D(diffuseMapU0, (uv).xy).xyz;
	
	vec3 bumpVec =		(2*texture2D(normalMapU1, (uv).xy)-1).xyz;
	vec3 lightVec=		normalize(lightDir);
	halfVec =			normalize(halfVec);
    
	float  attenuation =	texture1D(falloffMapU3, dot(lightDir,lightDir)).x;
	vec4 spotColor =	texture2DProj(spotlightMapU4, spotlightUv);
	float  rejectNeg =	texture1D(spotNegRejectMapU5, spotlightUv.z + 0.5).x;

	float specular = clamp(dot(halfVec, bumpVec.xyz), 0.0, 1.0);
	specular = pow(specular, 16)* lightColor.w * spotColor.w;
	
	oColor.xyz =	diffuse * dot(lightVec, bumpVec.xyz) *	lightColor.xyz * spotColor.xyz
					+ (specular * texture2D(specularMapU6, (uv).xy).xyz);
	oColor.xyz *= attenuation * rejectNeg;
    gl_FragColor = oColor;
}
