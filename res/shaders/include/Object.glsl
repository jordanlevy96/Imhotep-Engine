// What differs from object to object. Include it in the vertex section, after #version, in any shader that scene objects
// use. RenderSystem draws alike objects in one call and fills these in for each of them.

layout (location = 4) in mat4 model;        // the object's place in the world
layout (location = 8) in mat3 normalMatrix; // turns normals into the world; the result has no particular length
layout (location = 11) in vec4 color;
layout (location = 12) in vec3 lampColor;   // of the light that shines on the object; black when it has none
layout (location = 13) in vec3 lampPos;

// Call PassObjectData() from main(). For the fragment section: `flat in vec4 objectColor;`. Lighting.glsl reads the
// other two.
flat out vec4 objectColor;
flat out vec3 lightColor;
flat out vec3 lightPos;

void PassObjectData()
{
    objectColor = color;
    lightColor = lampColor;
    lightPos = lampPos;
}
