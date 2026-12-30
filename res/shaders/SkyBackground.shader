#shader vertex
#version 330 core

out vec2 vUV;

void main()
{
    // Fullscreen triangle in NDC:
    // gl_VertexID: 0 -> (-1,-1), 1 -> (3,-1), 2 -> (-1,3)
    vec2 pos;
    if (gl_VertexID == 0) pos = vec2(-1.0, -1.0);
    else if (gl_VertexID == 1) pos = vec2(3.0, -1.0);
    else pos = vec2(-1.0, 3.0);

    gl_Position = vec4(pos, 0.0, 1.0);
    vUV = pos * 0.5 + 0.5;
}

#shader fragment
#version 330 core

in vec2 vUV;
out vec4 FragColor;

uniform vec3 u_topColor;
uniform vec3 u_bottomColor;

uniform float u_horizonY;
uniform float u_horizonGlow;
uniform vec3 u_horizonColor;

uniform vec2 u_sunPos;
uniform float u_sunRadius;
uniform float u_sunGlow;
uniform vec3 u_sunColor;
uniform int u_sunStripeCount;
uniform float u_sunStripeFill;
uniform float u_sunStripeTopClear;
uniform float u_sunHorizonMix;

uniform float u_time;
uniform float u_aspect;

// For a sky that stays put in the world while the camera turns (SkyBackgroundRenderer::SetTurn)
uniform int u_turned;
uniform mat3 u_toWorld;    // From this camera's directions to the world's
uniform vec2 u_halfView;   // Half the view's width and height, one unit ahead
uniform vec2 u_tilt;       // Cosine and sine of how far the camera looks up
uniform float u_heading;   // How far it has turned to the right, in radians

uniform int u_mountainsEnabled;
uniform int u_mountainsOccludeSun;
uniform vec3 u_mountainColor;
uniform float u_mountainBaseY;
uniform float u_mountainHeight;
uniform float u_mountainScale;
uniform float u_mountainDetail;
uniform float u_mountainScrollSpeed;
uniform float u_mountainEdgePixels;

float saturate(float x) { return clamp(x, 0.0, 1.0); }

float hash11(float x)
{
    // GLSL 330-friendly hash.
    return fract(sin(x * 127.1) * 43758.5453123);
}

float noise1(float x)
{
    float i = floor(x);
    float f = fract(x);
    float a = hash11(i);
    float b = hash11(i + 1.0);
    float u = f * f * (3.0 - 2.0 * f);
    return mix(a, b, u);
}

float fbm1(float x)
{
    float v = 0.0;
    float a = 0.5;
    float f = 1.0;
    for (int i = 0; i < 5; i++)
    {
        v += a * noise1(x * f);
        f *= 2.0;
        a *= 0.5;
    }
    return v;
}

float mountainMask(vec2 uv)
{
    if (u_mountainsEnabled == 0)
    {
        return 0.0;
    }

    // Use aspect to keep mountain features consistent on wide screens.
    float x = (uv.x * 2.0 - 1.0) * u_aspect;
    float scroll = u_time * u_mountainScrollSpeed;
    float n0 = fbm1((x + scroll) * u_mountainScale);

    // Add a small amount of higher-frequency detail.
    float n1 = fbm1((x + scroll * 1.7) * u_mountainScale * 3.0);
    float n = mix(n0, n1, saturate(u_mountainDetail));

    // Mountain line in UV space.
    float yLine = u_mountainBaseY + u_mountainHeight * n;

    // Anti-aliased edge (in pixels, not a blur).
    float aa = max(fwidth(uv.y), 1e-6);
    float edge = aa * max(u_mountainEdgePixels, 0.0);
    return 1.0 - smoothstep(yLine - edge, yLine + edge, uv.y);
}

// The place on the untouched camera's screen that this pixel looks at. z is 0 for what is behind that camera.
vec3 sunView()
{
    if (u_turned == 0)
    {
        return vec3(vUV, 1.0);
    }
    const float kEdge = 0.05; // Closer to sideways than this, places are too far out to matter.
    vec3 dir = u_toWorld * normalize(vec3((vUV * 2.0 - 1.0) * u_halfView, -1.0));
    return vec3(dir.xy / (max(-dir.z, kEdge) * u_halfView) * 0.5 + 0.5, step(kEdge, -dir.z));
}

// The same for the sky's colors and mountains, which go all the way around: up and down move them, sideways only
// moves the mountains.
vec2 skyView()
{
    if (u_turned == 0)
    {
        return vUV;
    }
    float up = (vUV.y * 2.0 - 1.0) * u_halfView.y;
    float ahead = u_tilt.x - up * u_tilt.y;
    up = up * u_tilt.x + u_tilt.y;
    float y = up / (max(ahead, 1e-3) * u_halfView.y) * 0.5 + 0.5;
    return vec2(vUV.x + u_heading / u_halfView.x * 0.5, y);
}

void main()
{
    const float kHorizonTint = 0.65;

    vec2 sky = skyView();
    float t = saturate(sky.y);
    vec3 color = mix(u_bottomColor, u_topColor, t);

    // Horizon blend (short-tail, not "foggy")
    float h = abs(t - u_horizonY);
    float hg = (u_horizonGlow <= 0.0) ? 0.0 : (1.0 - smoothstep(0.0, u_horizonGlow, h));
    color = mix(color, u_horizonColor, saturate(hg) * kHorizonTint);

    // Sun disc + glow (synthwave style)
    // - Use aspect-correct distance so the sun stays circular on wide screens
    // - Use mix() for the disc so it doesn't wash out by adding into the sky gradient
    vec3 seen = sunView();
    vec2 sunD = seen.xy - u_sunPos;
    sunD.x *= u_aspect;
    float d = length(sunD);
    float aa = max(fwidth(d), 1e-6);

    float disc = (1.0 - smoothstep(u_sunRadius - aa, u_sunRadius + aa, d)) * seen.z;
    float glowR = u_sunRadius * (1.0 + max(u_sunGlow, 0.0));
    float glow = (1.0 - smoothstep(glowR * 0.5, glowR, d)) * seen.z;
    float halo = saturate(glow - disc);

    float yLocal = (seen.y - (u_sunPos.y - u_sunRadius)) / max(2.0 * u_sunRadius, 1e-6);
    yLocal = saturate(yLocal);

    vec3 sunBottom = mix(u_sunColor, u_horizonColor, saturate(u_sunHorizonMix));
    vec3 sunDiscColor = mix(sunBottom, u_sunColor, yLocal);

    // Horizontal stripe mask (gaps reveal the sky behind, like classic outrun suns).
    float stripeMask = 1.0;
    if (u_sunStripeCount > 0 && u_sunStripeFill < 1.0)
    {
        float topClear = saturate(u_sunStripeTopClear);
        float threshold = 1.0 - topClear;
        float fade = 0.02;
        float stripeRegion = 1.0 - smoothstep(threshold, threshold + fade, yLocal);

        float p = yLocal * float(u_sunStripeCount);
        float f = fract(p);
        float aaf = max(fwidth(p), 1e-6);
        float fill = saturate(u_sunStripeFill);
        float pattern = 1.0 - smoothstep(fill - aaf, fill + aaf, f);

        stripeMask = mix(1.0, pattern, stripeRegion);
    }

    float m = mountainMask(sky);
    if (u_mountainsOccludeSun != 0)
    {
        disc *= (1.0 - m);
        halo *= (1.0 - m);
    }

    float discAlpha = disc * stripeMask;
    color = mix(color, sunDiscColor, discAlpha);
    color += sunDiscColor * halo * 0.35;

    // Mountains overlay (in front of gradient + sun)
    color = mix(color, u_mountainColor, m);

    FragColor = vec4(saturate(color.r), saturate(color.g), saturate(color.b), 1.0);
}
