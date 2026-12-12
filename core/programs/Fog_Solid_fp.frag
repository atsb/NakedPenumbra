#version 120
// Translation of Fog_Solid_fp.cg.
varying vec4 hplColor0;
varying vec4 hplTexCoord0;
uniform sampler1D diffuseMapU0;
void main()
{
    gl_FragColor = texture1D(diffuseMapU0, hplTexCoord0.x) * hplColor0;
}
