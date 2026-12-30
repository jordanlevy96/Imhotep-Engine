// Lens: curved glass, zoom, dark corners and color fringes.
#shader vertex
#version 330 core
#include "../include/FullScreen.glsl"

#shader fragment
#version 330 core
in vec2 uv;
out vec4 FragColor;

uniform sampler2D picture;

uniform float curve = 0.15;  // { label = "Curve", min = -0.5, max = 0.5, hint = "Above 0 bulges like an old screen, below 0 pinches." }
uniform float zoom = 1.0;    // { label = "Zoom", min = 0.5, max = 2 }
uniform float corners = 0.4; // { label = "Dark corners", min = 0, max = 1 }
uniform float fringe = 0.0;  // { label = "Color fringes", min = 0, max = 1, hint = "Red and blue shift apart toward the sides." }

void main()
{
    // The curve: count from the middle, -1 to 1. The further out a pixel is, the further out it reads the picture.
    vec2 fromMiddle = uv * 2.0 - 1.0;
    vec2 bent = fromMiddle * (1.0 + curve * 0.5 * fromMiddle.yx * fromMiddle.yx);
    vec2 edge = bent * bent;

    // The zoom: read closer to the middle, and it gets larger.
    bent /= zoom;

    // The fringes: red comes from a little to the left, blue from a little to the right, more so at the sides.
    vec2 at = bent * 0.5 + 0.5;
    vec2 shift = vec2(fringe * 0.006 * bent.x, 0.0);
    vec3 color = vec3(texture(picture, at - shift).r, texture(picture, at).g, texture(picture, at + shift).b);

    // The dark corners: bright until near an edge, then down to black.
    color *= mix(1.0, clamp((1.0 - edge.x * edge.x) * (1.0 - edge.y * edge.y) * 1.6, 0.0, 1.0), corners);

    // Outside of the picture it is black, with a soft edge one pixel wide.
    vec2 inside = clamp((1.0 - abs(bent)) / max(fwidth(bent), vec2(1e-5)), 0.0, 1.0);
    if (curve != 0.0 || zoom != 1.0)
    {
        color *= inside.x * inside.y;
    }
    FragColor = vec4(color, 1.0);
}
