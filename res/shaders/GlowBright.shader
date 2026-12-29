// Glow, step 1: keep the bright parts of the picture, at half its size.
#shader vertex
#version 330 core
#include "include/FullScreen.glsl"

#shader fragment
#version 330 core
out vec4 FragColor;

uniform sampler2D picture;
uniform float threshold; // brightness where glowing starts, 0 to 1

const float DISPLAY_GAMMA = 2.2; // as in include/Lighting.glsl

vec3 BrightPart(ivec2 pixel)
{
    vec3 color = texelFetch(picture, min(pixel, textureSize(picture, 0) - 1), 0).rgb;
    // The strongest channel, not the average: pure magenta or blue is as bright as neon gets, but averages low.
    float brightness = max(color.r, max(color.g, color.b));
    // From nothing at the threshold to all of it at full brightness, so nothing pops in.
    // Capped below 1, so that a threshold of 1 still lets full brightness glow.
    float start = min(threshold, 0.99);
    float amount = clamp((brightness - start) / (1.0 - start), 0.0, 1.0);
    // Light only adds up correctly in linear values.
    return pow(color, vec3(DISPLAY_GAMMA)) * amount;
}

void main()
{
    // Each pixel of the picture counts exactly once and is judged before averaging, so thin lines are not lost.
    ivec2 corner = ivec2(gl_FragCoord.xy) * 2;
    vec3 sum = BrightPart(corner) + BrightPart(corner + ivec2(1, 0)) +
               BrightPart(corner + ivec2(0, 1)) + BrightPart(corner + ivec2(1, 1));
    FragColor = vec4(sum * 0.25, 1.0);
}
