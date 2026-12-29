// Glow, step 2: halve a picture with a small blur. Repeating it gives blurs of growing width.
#shader vertex
#version 330 core
#include "include/FullScreen.glsl"

#shader fragment
#version 330 core
in vec2 uv;
out vec4 FragColor;

uniform sampler2D source;

void main()
{
    // 13 smooth reads that overlap, after Jimenez, "Next Generation Post Processing in Call of Duty: Advanced
    // Warfare" (SIGGRAPH 2014). A plain 2x2 average makes blocky glows that flicker when something moves.
    vec2 px = 1.0 / vec2(textureSize(source, 0));
    vec3 middle = texture(source, uv).rgb;
    vec3 inner = texture(source, uv + px * vec2(-1.0, -1.0)).rgb + texture(source, uv + px * vec2(1.0, -1.0)).rgb +
                 texture(source, uv + px * vec2(-1.0, 1.0)).rgb + texture(source, uv + px * vec2(1.0, 1.0)).rgb;
    vec3 sides = texture(source, uv + px * vec2(-2.0, 0.0)).rgb + texture(source, uv + px * vec2(2.0, 0.0)).rgb +
                 texture(source, uv + px * vec2(0.0, -2.0)).rgb + texture(source, uv + px * vec2(0.0, 2.0)).rgb;
    vec3 corners = texture(source, uv + px * vec2(-2.0, -2.0)).rgb + texture(source, uv + px * vec2(2.0, -2.0)).rgb +
                   texture(source, uv + px * vec2(-2.0, 2.0)).rgb + texture(source, uv + px * vec2(2.0, 2.0)).rgb;
    // The weights of all 13 add up to 1, so shrinking neither adds nor loses light.
    FragColor = vec4(middle * 0.125 + inner * 0.125 + sides * 0.0625 + corners * 0.03125, 1.0);
}
