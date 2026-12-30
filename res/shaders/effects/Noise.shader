// Noise: film grain, static or streaks.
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

uniform float strength = 0.1; // { label = "Strength", min = 0, max = 1 }
uniform int rows = 400;       // { label = "Grains", min = 20, max = 1080, hint = "From top to bottom. Fewer are bigger." }
uniform float stretch = 1.0;  // { label = "Stretch", min = 1, max = 100, digits = 0, hint = "Pulls the grains into streaks." }
uniform float rate = 24.0;    // { label = "Changes per second", min = 0, max = 60, digits = 0, hint = "0 stands still." }
uniform bool colored = false; // { label = "Colored" }

void main()
{
    // Which grain this pixel is in: a grid of rows, with columns as wide as the stretch asks.
    vec2 pixels = vec2(textureSize(picture, 0));
    vec2 grain = uv * float(rows) * vec2(pixels.x / pixels.y / max(stretch, 1.0), 1.0);
    if (stretch > 1.0)
    {
        grain.x += Random(vec2(floor(grain.y), 5.1)); // so that the streaks' ends don't line up
    }
    grain = floor(grain);

    // Every grain gets a random number, and other ones as time goes on. Colored grains get one for each color.
    grain += vec2(3.7, 9.1) * mod(floor(time * rate), 97.0);
    vec3 noise = vec3(Random(grain));
    if (colored)
    {
        noise = vec3(noise.r, Random(grain + 17.3), Random(grain + 41.9));
    }

    // Add it to the picture: half of the grains make it darker, the others brighter.
    FragColor = vec4(clamp(texture(picture, uv).rgb + strength * (noise - 0.5), 0.0, 1.0), 1.0);
}
