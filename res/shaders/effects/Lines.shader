// Lines: stripes over the picture, still or moving. One wide line makes a band.
#shader vertex
#version 330 core
#include "../include/FullScreen.glsl"

#shader fragment
#version 330 core
in vec2 uv;
out vec4 FragColor;

uniform sampler2D picture;
uniform float time; // seconds

uniform float strength = 0.35;       // { label = "Strength", min = 0, max = 1 }
uniform int count = 240;             // { label = "Number of lines", min = 1, max = 480, hint = "In the picture's height. Lines too thin for the window fade out." }
uniform float sharpness = 0.0;       // { label = "Sharpness", min = 0, max = 1 }
uniform float angle = 0.0;           // { label = "Angle", min = 0, max = 180, digits = 0, hint = "0 is flat, 90 is upright." }
uniform float speed = 0.0;           // { label = "Speed", min = -4, max = 4, hint = "Lines per second. 0 stands still." }
uniform vec3 lineColor = vec3(0.0);  // { label = "Line color" }

const float TAU = 6.2831853;

void main()
{
    // How many lines there are up to this pixel, across them. The angle says which way that is, time moves them.
    vec2 pixels = vec2(textureSize(picture, 0));
    vec2 at = (uv - 0.5) * vec2(pixels.x / pixels.y, 1.0);
    float across = dot(at, vec2(sin(radians(angle)), cos(radians(angle)))) * float(count) + time * speed;

    // A wave with one top for each line. Sharpness cuts it into stripes: line is 1 on a line and 0 between two.
    float softness = mix(0.5, 0.02, sharpness);
    float line = smoothstep(0.5 - softness, 0.5 + softness, 0.5 - 0.5 * cos(across * TAU));

    // Lines thinner than about two pixels would shimmer, so they fade out.
    float visible = smoothstep(1.5, 3.0, pixels.y / float(max(count, 1)));

    // Go from the picture toward the line color, as far as the line is strong here.
    FragColor = vec4(mix(texture(picture, uv).rgb, lineColor, line * strength * visible), 1.0);
}
