#version 120
varying vec4 hplColor0;
varying vec4 hplTexCoord0;
uniform sampler2D diffuseMapU0;
void main()
{
    gl_FragColor = texture2D(diffuseMapU0, hplTexCoord0.xy) * hplColor0;
}
