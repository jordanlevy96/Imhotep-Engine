// Color: brightness, contrast, saturation, hue and tint.
#shader vertex
#version 330 core
#include "../include/FullScreen.glsl"

#shader fragment
#version 330 core
in vec2 uv;
out vec4 FragColor;

uniform sampler2D picture;

uniform float brightness = 1.0;    // { label = "Brightness", min = 0, max = 3 }
uniform float contrast = 1.0;      // { label = "Contrast", min = 0, max = 2 }
uniform float saturation = 1.0;    // { label = "Saturation", min = 0, max = 2, hint = "0 is black and white." }
uniform float hue = 0.0;           // { label = "Hue", min = -180, max = 180, digits = 0, hint = "Turns every color, in degrees." }
uniform vec3 bright = vec3(1.0);   // { label = "Bright parts", hint = "White changes nothing." }
uniform vec3 dark = vec3(0.0);     // { label = "Dark parts", hint = "Black changes nothing." }

void main()
{
    vec3 color = texture(picture, uv).rgb * brightness;
    color = (color - 0.5) * contrast + 0.5;
    color = mix(vec3(dot(color, vec3(0.2126, 0.7152, 0.0722))), color, saturation);

    // Turn around the line from black to white.
    float angle = radians(hue);
    vec3 axis = vec3(0.57735);
    color = color * cos(angle) + cross(axis, color) * sin(angle) + axis * dot(axis, color) * (1.0 - cos(angle));

    FragColor = vec4(mix(dark, bright, clamp(color, 0.0, 1.0)), 1.0);
}
