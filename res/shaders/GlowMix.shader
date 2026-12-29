// Glow, step 4: add the blurs to the picture.
#shader vertex
#version 330 core
#include "include/FullScreen.glsl"

#shader fragment
#version 330 core
#include "include/Tent.glsl"
in vec2 uv;
out vec4 FragColor;

uniform sampler2D picture;
uniform sampler2D glow;
uniform float strength;

const float DISPLAY_GAMMA = 2.2; // as in include/Lighting.glsl

void main()
{
    vec3 color = texture(picture, uv).rgb;
    vec3 light = Tent(glow, uv) * strength;

    // Fill the room each channel has left instead of adding, so nothing clips to a flat patch.
    vec3 linearColor = pow(color, vec3(DISPLAY_GAMMA));
    linearColor += (1.0 - linearColor) * (1.0 - exp(-light));
    FragColor = vec4(pow(linearColor, vec3(1.0 / DISPLAY_GAMMA)), 1.0);
}
