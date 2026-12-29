// Glow, step 3: enlarge a blur to twice its size. Blending adds it to the next larger one.
#shader vertex
#version 330 core
#include "include/FullScreen.glsl"

#shader fragment
#version 330 core
#include "include/Tent.glsl"
in vec2 uv;
out vec4 FragColor;

uniform sampler2D source;
uniform float weight;

void main()
{
    FragColor = vec4(Tent(source, uv) * weight, 1.0);
}
