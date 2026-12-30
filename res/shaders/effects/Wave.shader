// Wave: the picture ripples, or its rows jump.
#shader vertex
#version 330 core
#include "../include/FullScreen.glsl"

#shader fragment
#version 330 core
#include "../include/Random.glsl"
in vec2 uv;
out vec4 FragColor;

uniform sampler2D picture;
uniform float time; // seconds

uniform float strength = 0.01; // { label = "Strength", min = 0, max = 0.1, digits = 3, hint = "As a share of the picture's height." }
uniform float count = 4.0;     // { label = "Number of waves", min = 0.5, max = 40 }
uniform float speed = 0.5;     // { label = "Speed", min = -4, max = 4, hint = "Waves per second. 0 stands still." }
uniform int direction = 0;     // { label = "Moves", options = { { value = 0, label = "Sideways" }, { value = 1, label = "Up and down" } } }
uniform float jitter = 0.0;    // { label = "Jumping rows", min = 0, max = 1, hint = "Rows jump sideways at random, like a worn tape." }

const float TAU = 6.2831853;

void main()
{
    // Sizes count in shares of the picture's height. This turns them into shares of its width where needed.
    vec2 pixels = vec2(textureSize(picture, 0));
    vec2 toWidth = vec2(pixels.y / pixels.x, 1.0);

    // Every pixel shows the picture from another place. It starts as its own place and moves from there.
    vec2 at = uv;

    // The ripple: each row moves sideways by a wave, or each column up and down. Time makes the wave travel.
    if (direction == 0)
    {
        at.x += sin((uv.y * count + time * speed) * TAU) * strength * toWidth.x;
    }
    else
    {
        at.y += sin((uv.x / toWidth.x * count + time * speed) * TAU) * strength;
    }

    // The jumps: a random number for each of 240 rows, a new one 15 times a second. Multiplied by itself five times it
    // is nearly 0 for most rows, so only a few jump far.
    float jump = Random(vec2(floor(uv.y * 240.0), mod(floor(time * 15.0), 97.0))) * 2.0 - 1.0;
    at.x += jump * jump * jump * jump * jump * jitter * 0.05 * toWidth.x;

    // The color that the picture has there.
    FragColor = vec4(texture(picture, at).rgb, 1.0);
}
