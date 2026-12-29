#shader vertex
#version 330 core
layout (location = 0) in vec2 aPos;
layout (location = 1) in vec2 aInside;
layout (location = 2) in vec3 aShape;
layout (location = 3) in vec4 aColor;

out vec2 inside;
flat out vec3 shape;
flat out vec4 color;

void main()
{
    inside = aInside;
    shape = aShape;
    color = aColor;
    gl_Position = vec4(aPos, 0.0, 1.0);
}

#shader fragment
#version 330 core
in vec2 inside;     // Pixels along the line from its start, and across from its middle
flat in vec3 shape; // Pixels: half the width at the start and at the end, and the length
flat in vec4 color;
out vec4 FragColor;

void main()
{
    float along = clamp(inside.x, 0.0, shape.z);
    float halfWidth = mix(shape.x, shape.y, shape.z > 0.0 ? along / shape.z : 0.0);
    // Lines have round ends. An arrowhead has a flat one.
    float beyond = shape.x != shape.y && inside.x < 0.0 ? 1000.0 : inside.x - along;
    float coverage = clamp(halfWidth - length(vec2(beyond, inside.y)) + 0.5, 0.0, 1.0);
    if (coverage <= 0.0)
        discard;
    FragColor = vec4(color.rgb, color.a * coverage);
}
