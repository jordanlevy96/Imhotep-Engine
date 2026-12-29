// Light and color shared by the lit shaders. Include it in the fragment section, after #version and SunShadow.glsl.
//
// Colors arrive as display values (what you would pick in a paint program). Light only adds up correctly in
// linear values, so LitColor converts them, sums the light, and converts the result back for the screen.
// RenderSystem sets the uniforms. The vertex section must include Object.glsl.

uniform vec3 viewPos;

// The light named by the object's Lighting component. Black when it has none.
flat in vec3 lightColor;
flat in vec3 lightPos;

// The scene's environment (SceneEnvironment.h).
uniform vec3 sunColor;
uniform float sunIntensity;
uniform vec3 ambientSky;
uniform vec3 ambientGround;
uniform float exposure;

const float DISPLAY_GAMMA = 2.2;
const float SPECULAR_STRENGTH = 0.12;
const float SHININESS = 48.0;

vec3 ToLinear(vec3 display)
{
    return pow(max(display, vec3(0.0)), vec3(DISPLAY_GAMMA));
}

// Fit any brightness to the screen. Colors keep their hue: only the brightest part is compressed, and very bright
// colors fade toward white. This is the highlight half of the Khronos PBR Neutral tone mapper.
vec3 ToneMap(vec3 color)
{
    const float START = 0.76;
    const float DESATURATION = 0.15;

    float peak = max(color.r, max(color.g, color.b));
    if (peak <= START)
    {
        return color;
    }
    float range = 1.0 - START;
    float newPeak = 1.0 - range * range / (peak + range - START);
    float fade = 1.0 / (DESATURATION * (peak - newPeak) + 1.0);
    return mix(vec3(newPeak), color * (newPeak / peak), fade);
}

vec3 ToDisplay(vec3 color)
{
    return pow(ToneMap(color * exposure), vec3(1.0 / DISPLAY_GAMMA));
}

// Light from one direction: matte color plus a small highlight. All linear; the vectors have unit length.
vec3 DirectLight(vec3 color, vec3 normal, vec3 toLight, vec3 toViewer, vec3 light)
{
    float facing = max(dot(normal, toLight), 0.0);
    if (facing <= 0.0)
    {
        return vec3(0.0);
    }
    vec3 halfway = normalize(toLight + toViewer);
    float highlight = SPECULAR_STRENGTH * pow(max(dot(normal, halfway), 0.0), SHININESS);
    return (color + highlight) * facing * light;
}

// Display color of a lit surface. The normal needs no particular length.
vec3 LitColor(vec3 displayColor, vec3 worldNormal, vec3 worldPos)
{
    vec3 color = ToLinear(displayColor);
    vec3 normal = normalize(worldNormal);
    vec3 toViewer = normalize(viewPos - worldPos);

    vec3 ambient = mix(ToLinear(ambientGround), ToLinear(ambientSky), normal.y * 0.5 + 0.5);
    vec3 result = color * ambient;
    result += DirectLight(color, normal, -sunDirection, toViewer, ToLinear(sunColor) * sunIntensity) *
              SunReaching(worldPos, normal);
    result += DirectLight(color, normal, normalize(lightPos - worldPos), toViewer, ToLinear(lightColor));
    return ToDisplay(result);
}
