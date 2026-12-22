#shader vertex
#version 330 core

// Full-screen triangle from gl_VertexID (no vertex buffer needed).
void main()
{
    vec2 pos = vec2((gl_VertexID == 1) ? 3.0 : -1.0, (gl_VertexID == 2) ? 3.0 : -1.0);
    gl_Position = vec4(pos, 0.0, 1.0);
}

#shader fragment
#version 330 core
out vec4 FragColor;

uniform sampler2D mask;      // R8 silhouette, same size as the target rectangle
uniform vec2 rectOrigin;     // Target rectangle origin in framebuffer pixels
uniform vec4 outlineColor;
uniform float outlineWidth;  // Pixels, at most 8
uniform float fillAlpha;     // Tint over the selected mesh itself

const int kMaxRadius = 9;

void main()
{
    ivec2 size = textureSize(mask, 0);
    ivec2 p = ivec2(gl_FragCoord.xy - rectOrigin);

    if (texelFetch(mask, p, 0).r > 0.5)
    {
        // Inside the silhouette: optional tint, never the outline.
        if (fillAlpha <= 0.0)
            discard;
        FragColor = vec4(outlineColor.rgb, outlineColor.a * fillAlpha);
        return;
    }

    // Outside: coverage falls off with distance to the nearest silhouette pixel,
    // giving a solid band of outlineWidth pixels with a soft 1px outer edge.
    int radius = min(int(ceil(outlineWidth)) + 1, kMaxRadius);
    float coverage = 0.0;
    for (int y = -kMaxRadius; y <= kMaxRadius; ++y)
    {
        if (abs(y) > radius)
            continue;
        for (int x = -kMaxRadius; x <= kMaxRadius; ++x)
        {
            if (abs(x) > radius)
                continue;
            ivec2 q = p + ivec2(x, y);
            if (q.x < 0 || q.y < 0 || q.x >= size.x || q.y >= size.y)
                continue;
            if (texelFetch(mask, q, 0).r > 0.5)
            {
                float d = length(vec2(x, y));
                coverage = max(coverage, clamp(outlineWidth + 0.5 - d, 0.0, 1.0));
            }
        }
    }

    if (coverage <= 0.0)
        discard;
    FragColor = vec4(outlineColor.rgb, outlineColor.a * coverage);
}
