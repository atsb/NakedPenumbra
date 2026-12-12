#version 120
// Translation of refract_water_vp.cg.
varying vec4 hplColor0;
varying vec4 hplTexCoord0;
varying vec4 hplTexCoord1;
varying vec4 hplTexCoord2;
uniform vec3 EyePos;
uniform mat4 worldViewProj;
void main()
{
    vec4 position = gl_Vertex;
    vec4 color = gl_Color;
    vec2 uv = gl_MultiTexCoord0.xy;
    vec3 normal = gl_Normal;
    vec4 clipPosition = worldViewProj * position;
    vec3 eyePos = normalize(EyePos - position.xyz);
    gl_Position = clipPosition;
    hplColor0 = color;
    hplTexCoord0 = vec4(uv, 0.0, 1.0);
    hplTexCoord1 = vec4(normal, 1.0);
    hplTexCoord2 = vec4(eyePos, 1.0);

    // Preserve original Cg COLOR/TEXCOORD semantics for fixed-function passes.
    gl_FrontColor = hplColor0;
    gl_TexCoord[0] = hplTexCoord0;
    gl_TexCoord[1] = hplTexCoord1;
    gl_TexCoord[2] = hplTexCoord2;
}
