#version 120
varying vec4 hplTexCoord0;
uniform sampler2D diffuseMapU0;
uniform vec3 ambientColor;
void main()
{
    vec4 color = texture2D(diffuseMapU0, hplTexCoord0.xy);
    color.rgb *= ambientColor;
    gl_FragColor = color;
}
