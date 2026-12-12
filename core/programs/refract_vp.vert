#version 120
// Translation of refract_vp.cg.
varying vec4 hplColor0;
varying vec4 hplTexCoord0;
uniform mat4 worldViewProj;
void main()
{
    vec4 position = gl_Vertex;
    vec4 color = gl_Color;
    vec2 uv = gl_MultiTexCoord0.xy;
    vec4 clipPosition = worldViewProj * position;
    gl_Position = clipPosition;
    hplColor0 = color;
    hplTexCoord0 = vec4(uv, 0.0, 1.0);

    // Preserve original Cg COLOR/TEXCOORD semantics for fixed-function passes.
    gl_FrontColor = hplColor0;
    gl_TexCoord[0] = hplTexCoord0;
}
