#shader vertex
#version 330 core
#include "include/Object.glsl"

layout (location = 0) in vec3 aPos;
layout (location = 1) in vec3 aNormal;

out vec3 FragPos;
out vec3 Normal;
out vec3 LocalPos;
out vec3 LocalNormal;

uniform mat4 view;
uniform mat4 projection;

void main()
{
    SetObjectColor();
    FragPos = vec3(model * vec4(aPos, 1.0));
    Normal = normalMatrix * aNormal;
    LocalPos = aPos;
    LocalNormal = aNormal;
    gl_Position = projection * view * vec4(FragPos, 1.0f);
}

#shader fragment
#version 330 core
#include "include/SunShadow.glsl"
#include "include/Lighting.glsl"

out vec4 FragColor;

in vec3 Normal;
in vec3 FragPos;
in vec3 LocalPos;
in vec3 LocalNormal;

flat in vec4 objectColor;

void main()
{
    vec3 result = LitColor(objectColor.rgb, Normal, FragPos);

    // Face-border outlines, found in object space so they follow the cube as it turns.
    vec3 absNorm = abs(LocalNormal);
    float maxAbsPos = max(max(abs(LocalPos.x), abs(LocalPos.y)), abs(LocalPos.z));
    vec3 unitPos = LocalPos / maxAbsPos;
    vec2 faceUV = vec2(unitPos.x, unitPos.y);
    if (absNorm.x > absNorm.y && absNorm.x > absNorm.z)
    {
        faceUV = vec2(unitPos.y, unitPos.z);
    }
    else if (absNorm.y > absNorm.z)
    {
        faceUV = vec2(unitPos.x, unitPos.z);
    }

    float edgeDist = min(1.0 - abs(faceUV.x), 1.0 - abs(faceUV.y));
    float outlinePx = 2.0;
    float edgeWidth = fwidth(edgeDist) * outlinePx;
    float faceOutlineIntensity = smoothstep(0.0, edgeWidth, edgeDist);

    // Mix outline color (dark) with lit color
    vec3 outlineColor = vec3(0.0, 0.0, 0.0);  // Black outline
    result = mix(outlineColor, result, faceOutlineIntensity);

    FragColor = vec4(result, objectColor.a);
}
