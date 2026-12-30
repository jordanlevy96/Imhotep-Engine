// Bloom: bright parts of the picture bleed light, like a neon sign.
// Glow.cpp makes the blurs that this adds to the picture, and reads threshold and size, which are here to be settings.
#shader vertex
#version 330 core
#include "../include/FullScreen.glsl"

#shader fragment
#version 330 core
#include "../include/Tent.glsl"
in vec2 uv;
out vec4 FragColor;

uniform sampler2D picture;
uniform sampler2D glow;
uniform float strength = 1.0;  // { label = "Strength", min = 0, max = 4, hint = "How much light is added." }
uniform float threshold = 0.9; // { label = "Threshold", min = 0, max = 1, hint = "Brightness where glowing starts. Lower makes more of the picture glow." }
uniform float size = 0.1;      // { label = "Size", min = 0, max = 0.5, hint = "How far the light reaches, as a share of the picture's height." }

const float DISPLAY_GAMMA = 2.2; // as in include/Lighting.glsl

void main()
{
    // The picture as it was, and the blurred light of its bright parts.
    vec3 color = texture(picture, uv).rgb;
    vec3 light = Tent(glow, uv) * strength;

    // Add the light, but only into the room that each color has left, so that nothing becomes a flat white patch.
    vec3 linearColor = pow(color, vec3(DISPLAY_GAMMA));
    linearColor += (1.0 - linearColor) * (1.0 - exp(-light));
    FragColor = vec4(pow(linearColor, vec3(1.0 / DISPLAY_GAMMA)), 1.0);
}
