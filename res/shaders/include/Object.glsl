// What differs from object to object. Include it in the vertex section, after #version, in any shader that scene objects
// use. RenderSystem draws alike objects in one call and fills these in for each of them.

layout (location = 4) in mat4 model;        // the object's place in the world
layout (location = 8) in mat3 normalMatrix; // turns normals into the world; the result has no particular length
layout (location = 11) in vec4 color;

// For the fragment section: `flat in vec4 objectColor;`. Call SetObjectColor() from main().
flat out vec4 objectColor;

void SetObjectColor()
{
    objectColor = color;
}
