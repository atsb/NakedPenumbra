#version 120
// Faithful GLSL 1.20 translation of Ambient/Color material output semantics.
varying vec4 hplColor0;
varying vec4 hplTexCoord0;
uniform sampler2D diffuseMapU0;
void main()
{
    // Cg: oColor = tex2D(diffuseMap, uv) * color;
    gl_FragColor = texture2D(diffuseMapU0, hplTexCoord0.xy) * hplColor0;
}
