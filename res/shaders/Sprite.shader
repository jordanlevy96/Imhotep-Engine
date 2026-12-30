// Pictures in the scene, drawn by SpriteSystem. Their light is painted in.
#shader vertex
#version 330 core
layout(location = 0) in vec3 position; // Of square.obj: 0 to 1
layout(location = 4) in vec3 corner;
layout(location = 5) in vec3 right;
layout(location = 6) in vec3 up;
layout(location = 7) in vec4 pictureTint;
layout(location = 8) in vec2 frameAndSheet;

uniform mat4 worldToScreen;

out vec2 uv;
flat out vec4 tint;
flat out float frame;
flat out int sheet;

void main()
{
    gl_Position = worldToScreen * vec4(corner + right * position.x + up * position.y, 1.0);
    uv = vec2(position.x, 1.0 - position.y); // Picture files start at the top.
    tint = pictureTint;
    frame = frameAndSheet.x;
    sheet = int(frameAndSheet.y);
}

#shader fragment
#version 330 core
in vec2 uv;
flat in vec4 tint;
flat in float frame;
flat in int sheet;

uniform sampler2DArray sheets[8]; // SpritePlan::MaxSheets
uniform bool onlyShape;           // In the plain tint, for clicks and outlines

out vec4 FragColor;

// GLSL 3.30 takes only constants as an index, and the slopes must be measured before the pixels go separate ways.
vec4 Picture(vec3 at, vec2 across, vec2 down)
{
    switch (sheet)
    {
    case 0: return textureGrad(sheets[0], at, across, down);
    case 1: return textureGrad(sheets[1], at, across, down);
    case 2: return textureGrad(sheets[2], at, across, down);
    case 3: return textureGrad(sheets[3], at, across, down);
    case 4: return textureGrad(sheets[4], at, across, down);
    case 5: return textureGrad(sheets[5], at, across, down);
    case 6: return textureGrad(sheets[6], at, across, down);
    default: return textureGrad(sheets[7], at, across, down);
    }
}

void main()
{
    vec4 color = Picture(vec3(uv, frame), dFdx(uv), dFdy(uv));
    if (onlyShape && color.a < 0.25)
    {
        discard;
    }
    FragColor = onlyShape ? tint : color * tint;
}
