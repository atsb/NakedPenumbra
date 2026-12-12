#version 120
#extension GL_ARB_texture_rectangle : enable
// Faithful GLSL 1.20 translation of PostEffect_Motion_fp.cg.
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

    // Cg uses clamp(ceil(max(abs(velocity.x), abs(velocity.y))/2), 1, 16).
    float samples = clamp(ceil(max(abs(velocity.x), abs(velocity.y)) / 2.0), 1.0, 16.0);
    float w = 1.0 / samples;
    vec2 stepVector = velocity / samples;
    vec4 accumulated = vec4(0.0);

    // Match Cg exactly: sample at wpos, then advance by velocity/samples.
    for (float i = 0.0; i < samples; i += 1.0)
    {
        accumulated += texture2DRect(screenTexU0, wpos) * w;
        wpos += stepVector;
    }
    gl_FragColor = accumulated;
}
