#version 120
#extension GL_ARB_texture_rectangle : enable
// Translation of refract_water_fp.cg. The normal/eye varyings are declared for
// interface compatibility although the corresponding Fresnel code is commented out in Cg.
varying vec4 hplColor0;
varying vec4 hplTexCoord0;
varying vec4 hplTexCoord1;
varying vec4 hplTexCoord2;
uniform sampler2DRect screenMapU0;
uniform sampler2D refractMapU1;
uniform sampler2D diffuseMapU2;
uniform vec2 screenSize;
uniform float scale;
uniform float t;
void main()
{
    vec4 inPos = gl_FragCoord;
    vec2 uv = hplTexCoord0.xy;
    vec4 color = hplColor0;

    vec2 uv_offset1 = uv;
    uv_offset1.x += sin(t * 0.8 + uv.y * 10.0) * 0.04;
    uv_offset1.y += sin(t * 0.8 + uv_offset1.x * 10.0) * 0.04;
    vec3 offset1 = (texture2D(refractMapU1, uv_offset1).rgb * 2.0) - vec3(1.0);

    vec2 uv_offset2 = uv;
    uv_offset2.x += sin(t * -2.6 + uv.y * 12.0) * 0.03;
    uv_offset2.y += sin(t * -2.6 + uv_offset2.x * 12.0) * 0.03;
    vec3 offset2 = (texture2D(refractMapU1, uv_offset2).rgb * 2.0) - vec3(1.0);
    offset2.xy = -offset2.xy;

    vec3 offset = normalize(offset1 * 0.7 + offset2 * 0.3);
    vec3 waterColor = texture2D(diffuseMapU2, uv_offset1).rgb;

    vec4 screenColor = texture2DRect(screenMapU0, inPos.xy + offset.xy * -scale);
    if (screenColor.a < 0.5)
        screenColor = texture2DRect(screenMapU0, inPos.xy);

    // Cg only defines RGB before the scalar operations. Preserve sampled scene
    // alpha deterministically rather than leaking an undefined output component.
    vec4 outputColor = vec4(screenColor.rgb * waterColor, screenColor.a);
    float reflection = clamp(dot(vec3(1.0 / 3.0), offset), 0.0, 1.0);
    outputColor.rgb *= reflection * 0.5 + 0.5;
    outputColor.rgb += vec3(pow(reflection, 8.0) * 5.0);
    gl_FragColor = outputColor;
}
