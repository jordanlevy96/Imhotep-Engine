// What an object looks like when its own shader can't draw it (RenderSystem::FindShaderProblem): pink, so it is noticed.
#shader vertex
#version 330 core
#include "include/Object.glsl"

layout (location = 0) in vec3 aPos;
layout (location = 1) in vec3 aNormal;

out vec3 Normal;

uniform mat4 view;
uniform mat4 projection;

void main()
{
    PassObjectData();
    Normal = normalMatrix * aNormal;
    gl_Position = projection * view * model * vec4(aPos, 1.0);
}

#shader fragment
#version 330 core
in vec3 Normal;

out vec4 FragColor;

void main()
{
    // Sides differ a little, so the shape shows without a light.
    float shade = 0.8 + 0.2 * dot(normalize(Normal), normalize(vec3(0.3, 0.9, 0.5)));
    FragColor = vec4(shade * vec3(1.0, 0.0, 0.85), 1.0);
}
