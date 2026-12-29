// Shadows from the scene's sun, for any shader that wants them. Include it in the fragment section, after #version.
// RenderSystem::SetShadowUniforms sets the uniforms.

uniform vec3 sunDirection; // the way the light travels, unit length

// The map of what the sun reaches (ShadowMap.h).
uniform sampler2DShadow sunShadowMap;
uniform mat4 worldToSunShadowMap; // to map coordinates and depth, all 0 to 1
uniform float sunShadowPixel;     // world size of one map pixel
uniform float sunShadows;         // how much of the sun a shadow takes away; 0 when there is no map

// How much of the sun reaches a point: 1 in the open, 1 - sunShadows deep in a shadow.
float SunReaching(vec3 worldPos, vec3 normal)
{
    float facing = dot(normal, -sunDirection);
    if (sunShadows <= 0.0 || facing <= 0.0)
    {
        return 1.0; // Surfaces turned away get no sun to begin with.
    }

    // The map holds one depth per pixel, so a tilted surface would shade itself in stripes. Look from slightly above
    // it, by as much as the tilt can hide within the pixels read below.
    const float REACH = 3.0;
    vec3 above = worldPos + normal * (REACH * sunShadowPixel * sqrt(max(1.0 - facing * facing, 0.0)));
    vec3 at = (worldToSunShadowMap * vec4(above, 1.0)).xyz;
    at.z = min(at.z, 1.0); // The ground can lie beyond the map's depth. Some graphics cards would call all of it shaded.

    // Soft edge: nine reads weighted toward the middle, each already blended over four map pixels.
    vec2 pixel = 1.0 / vec2(textureSize(sunShadowMap, 0));
    float open = 0.0;
    for (int y = -1; y <= 1; ++y)
    {
        for (int x = -1; x <= 1; ++x)
        {
            float weight = float((2 - abs(x)) * (2 - abs(y))) / 16.0;
            open += weight * texture(sunShadowMap, vec3(at.xy + vec2(x, y) * pixel, at.z));
        }
    }
    return mix(1.0, open, sunShadows);
}
