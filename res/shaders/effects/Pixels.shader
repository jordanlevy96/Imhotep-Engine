// Pixels: big pixels and few colors, like an old console.
#shader vertex
#version 330 core
#include "../include/FullScreen.glsl"

#shader fragment
#version 330 core
in vec2 uv;
out vec4 FragColor;

uniform sampler2D picture;

uniform int rows = 180;      // { label = "Rows of pixels", min = 20, max = 540, hint = "From top to bottom. Fewer are bigger." }
uniform int shades = 0;      // { label = "Shades", min = 0, max = 16, hint = "Of red, green and blue each. 0 keeps all colors." }
uniform float dither = 0.5;  // { label = "Dither", min = 0, max = 1, hint = "Mixes the shades in a dot pattern." }

const float PATTERN[16] = float[](0., 8., 2., 10., 12., 4., 14., 6., 3., 11., 1., 9., 15., 7., 13., 5.);

void main()
{
    // Which big pixel this one is in. They are as wide as they are high.
    vec2 size = vec2(textureSize(picture, 0));
    vec2 grid = vec2(max(round(float(rows) * size.x / size.y), 1.0), float(max(rows, 1)));
    vec2 pixel = floor(uv * grid);

    // Its color: the average of four places, the middle of each quarter, so that thin things don't flicker as they move.
    vec3 color = vec3(0.0);
    for (int i = 0; i < 4; ++i)
    {
        color += texture(picture, (pixel + vec2(0.25 + 0.5 * float(i % 2), 0.25 + 0.5 * float(i / 2))) / grid).rgb * 0.25;
    }

    // Fewer shades: round each color to one of the steps. The pattern shifts the rounding a little from pixel to pixel,
    // so that neighbors mix to the shade between.
    if (shades > 1)
    {
        ivec2 place = ivec2(pixel) % 4;
        float threshold = (PATTERN[place.y * 4 + place.x] + 0.5) / 16.0 - 0.5;
        float steps = float(shades - 1);
        color = clamp(floor(color * steps + 0.5 + threshold * dither) / steps, 0.0, 1.0);
    }
    FragColor = vec4(color, 1.0);
}
