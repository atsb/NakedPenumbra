#version 120
#extension GL_ARB_texture_rectangle : enable
// Translation of PostEffect_Motion_staticloop_fp.cg (fixed 16-tap path).
varying vec4 hplTex0;
varying vec4 hplTex1;
uniform sampler2DRect screenTexU0;
uniform vec2 halfScreenSize;
void main()
{
    vec2 wpos = gl_FragCoord.xy;
    vec2 p1 = hplTex0.xy / hplTex0.w;
    vec2 p2 = hplTex1.xy / hplTex1.w;
    vec2 velocity = (p2 - p1) * halfScreenSize;
    const float samples = 16.0;
    const float w = 1.0 / samples;
    vec2 stepVector = velocity / samples;
    vec4 accumulated = vec4(0.0);
    for (int i = 0; i < 16; ++i)
    {
        accumulated += texture2DRect(screenTexU0, wpos) * w;
        wpos += stepVector;
    }
    gl_FragColor = accumulated;
}
