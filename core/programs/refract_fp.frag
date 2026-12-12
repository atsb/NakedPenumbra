#version 120
#extension GL_ARB_texture_rectangle : enable
// Translation of refract_fp.cg. Rectangle coordinates are window-space pixels.
varying vec4 hplColor0;
varying vec4 hplTexCoord0;
uniform sampler2DRect screenMapU0;
uniform sampler2D refractMapU1;
uniform vec2 screenSize;
uniform float scale;
void main()
{
    vec4 inPos = gl_FragCoord;
    vec4 color = hplColor0;
    vec2 uv = hplTexCoord0.xy;
    vec3 offset = ((texture2D(refractMapU1, uv) * 2.0).rgb - vec3(1.0)) * color.a;
    gl_FragColor = texture2DRect(screenMapU0, inPos.xy - (offset.xy * scale) / inPos.z);
}
