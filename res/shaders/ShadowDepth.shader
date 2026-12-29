// Draws an object into the sun's shadow map (ShadowMap.cpp). Only depth is kept.
#shader vertex
#version 330 core
layout (location = 0) in vec3 aPos;
layout (location = 4) in mat4 model; // one per object, as in include/Object.glsl

uniform mat4 worldToClip;

void main()
{
    gl_Position = worldToClip * model * vec4(aPos, 1.0);
}

#shader fragment
#version 330 core

void main()
{
}
