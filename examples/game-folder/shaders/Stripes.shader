// The engine's lighting on striped sides. The included files are the engine's too.
#shader vertex
#version 330 core
#include "include/Object.glsl"

layout (location = 0) in vec3 aPos;
layout (location = 1) in vec3 aNormal;

out vec3 FragPos;
out vec3 Normal;
out float Height;

uniform mat4 view;
uniform mat4 projection;

void main()
{
    PassObjectData();
    FragPos = vec3(model * vec4(aPos, 1.0));
    Normal = normalMatrix * aNormal;
    Height = aPos.y;
    gl_Position = projection * view * vec4(FragPos, 1.0);
}

#shader fragment
#version 330 core
#include "include/SunShadow.glsl"
#include "include/Lighting.glsl"

out vec4 FragColor;

in vec3 FragPos;
in vec3 Normal;
in float Height;

flat in vec4 objectColor;

void main()
{
    float stripe = step(0.5, fract(Height * 3.0 + 0.25));
    vec3 color = mix(objectColor.rgb, vec3(0.95), stripe);
    FragColor = vec4(LitColor(color, Normal, FragPos), objectColor.a);
}
