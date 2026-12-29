// Old TV: the picture on a curved tube, drawn in lines, with a little static.
// An effect is this one file. Each uniform with braces behind it is a setting: a slider in the editor, and a field of
// the effect in a scene file. The format is in docs/architecture/API_CONTRACTS.md, Screen effects.
#shader vertex
#version 330 core
#include "../include/FullScreen.glsl"

#shader fragment
#version 330 core
in vec2 uv;
out vec4 FragColor;

uniform sampler2D picture;
uniform float time; // seconds

uniform float curve = 0.15;     // { group = "Tube", label = "Curved glass", min = 0, max = 0.5 }
uniform float corners = 0.4;    // { group = "Tube", label = "Dark corners", min = 0, max = 1 }
uniform vec3 glass = vec3(1.0); // { group = "Tube", label = "Glass color", color = true, hint = "White changes nothing." }
uniform float lines = 0.35;     // { group = "Lines", label = "Dark lines", min = 0, max = 1, hint = "How dark the gaps between the lines are." }
uniform int lineCount = 240;    // { group = "Lines", label = "Number of lines", min = 60, max = 480, hint = "From top to bottom. Lines too thin for the window fade out." }
uniform float fringe = 0.3;     // { group = "Signal", label = "Color fringes", min = 0, max = 1, hint = "Red and blue shift apart toward the sides." }
uniform float noise = 0.08;     // { group = "Signal", label = "Static", min = 0, max = 0.5 }
uniform float band = 0.06;      // { group = "Signal", label = "Rolling band", min = 0, max = 0.3, hint = "A brighter band that wanders down the picture." }

const float TAU = 6.2831853;

float Random(vec2 at)
{
    return fract(sin(dot(at, vec2(12.9898, 78.233))) * 43758.5453);
}

void main()
{
    // From the middle of the glass, -1 to 1. The further out, the further the picture bends back.
    vec2 fromMiddle = uv * 2.0 - 1.0;
    vec2 bent = fromMiddle * (1.0 + curve * 0.5 * fromMiddle.yx * fromMiddle.yx);
    vec2 at = bent * 0.5 + 0.5;

    vec2 shift = vec2(fringe * 0.006 * bent.x, 0.0);
    vec3 color = vec3(texture(picture, at - shift).r, texture(picture, at).g, texture(picture, at + shift).b);

    // Lines thinner than about two pixels would shimmer, so they fade out.
    float pixelsPerLine = float(textureSize(picture, 0).y) / float(max(lineCount, 1));
    float gap = 0.5 + 0.5 * cos(at.y * float(lineCount) * TAU);
    color *= 1.0 - lines * gap * smoothstep(1.5, 3.0, pixelsPerLine);

    color += band * smoothstep(0.25, 0.0, abs(fract(at.y + time * 0.12) - 0.5));
    color += noise * (Random(floor(gl_FragCoord.xy * 0.5) + vec2(3.7, 9.1) * mod(floor(time * 24.0), 97.0)) - 0.5);

    vec2 edge = bent * bent;
    color *= glass * mix(1.0, clamp((1.0 - edge.x * edge.x) * (1.0 - edge.y * edge.y) * 1.6, 0.0, 1.0), corners);

    // Outside the bent picture there is only the dark frame, with a soft edge one pixel wide.
    vec2 inside = clamp((1.0 - abs(bent)) / max(fwidth(bent), vec2(1e-5)), 0.0, 1.0);
    FragColor = vec4(max(color, 0.0) * inside.x * inside.y, 1.0);
}
