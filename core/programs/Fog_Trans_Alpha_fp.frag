#version 120
// Translation of Fog_Trans_Alpha_fp.cg.
varying vec4 hplColor0;
varying vec4 hplTexCoord0;
varying vec4 hplTexCoord1;
uniform sampler2D diffuseMapU0;
uniform sampler1D fogMapU1;
void main()
{
    gl_FragColor = texture2D(diffuseMapU0, hplTexCoord0.xy)
                 * texture1D(fogMapU1, hplTexCoord1.x) * hplColor0;
}
