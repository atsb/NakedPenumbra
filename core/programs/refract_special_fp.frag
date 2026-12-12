#version 120
#extension GL_ARB_texture_rectangle : enable
// Translation of refract_special_fp.cg.
varying vec4 hplColor0;
varying vec4 hplTexCoord0;
uniform sampler2DRect screenMapU0;
uniform sampler2D refractMapU1;
uniform sampler2D alphaMapU2;
uniform vec2 screenSize;
uniform float t;
uniform float scale;
void main()
{
    vec4 inPos = gl_FragCoord;
    vec4 color = hplColor0;
    vec2 uv = hplTexCoord0.xy;
    float alpha = texture2D(alphaMapU2, uv).x;
    vec2 uv2 = inPos.xy / screenSize;
    uv2.x += sin(t + uv2.y * 10.0) * 0.001 * scale;
    uv2.y += sin(t + uv2.x * 10.0) * 0.001 * scale;
    vec3 offset = ((texture2D(refractMapU1, uv2) * 2.0).rgb - vec3(1.0)) * alpha * color.a;
    vec4 scene = texture2DRect(screenMapU0, inPos.xy - offset.xy * scale);
    gl_FragColor = scene;
}
