#version 120
// Translation of Fog_Trans_ModX2_fp.cg.
varying vec4 hplTexCoord0;
varying vec4 hplTexCoord1;
uniform sampler2D diffuseMapU0;
uniform sampler1D fogMapU1;
void main()
{
    vec4 diffuse = texture2D(diffuseMapU0, hplTexCoord0.xy);
    float alpha = texture1D(fogMapU1, hplTexCoord1.x).w;
    gl_FragColor = vec4(diffuse.rgb * alpha + vec3(0.5) * (1.0 - alpha), diffuse.a);
}
