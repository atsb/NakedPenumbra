#version 120
varying vec4 hplColor0;
varying vec4 hplTexCoord0;
varying vec4 hplTexCoord1;
varying vec4 hplTexCoord2;
uniform sampler2D diffuseMapU0;
uniform sampler2D normalMapU1;
uniform sampler2D spotlightMapU3;
uniform samplerCube normalCubeMapU2;
void main() {
    vec4 pos = gl_FragCoord;
    vec4 lightColor = hplColor0;
    vec3 uv = hplTexCoord0.xyz;
    vec3 lightDir = hplTexCoord1.xyz;
    vec3 spotlightUv = hplTexCoord2.xyz;
    vec4 oColor = vec4(0.0);
vec3 diffuse =		texture2D(diffuseMapU0, (uv).xy).xyz;
	
	vec3 bumpVec =		(2*texture2D(normalMapU1, (uv).xy)-1).xyz;
	vec3 lightVec=		(2*textureCube(normalCubeMapU2, lightDir)-1).xyz;
    
	vec3 spotColor =	texture2DProj(spotlightMapU3, spotlightUv).xyz;
	
	oColor.xyz =		diffuse * dot(lightVec, bumpVec) * lightColor.xyz * spotColor;
    gl_FragColor = oColor;
}
