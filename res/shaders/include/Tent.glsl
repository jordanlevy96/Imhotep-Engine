// Smooth enlarging: a weighted average of 3x3 reads. Plain enlarging shows the small picture's pixels as squares.
vec3 Tent(sampler2D source, vec2 uv)
{
    vec2 px = 1.0 / vec2(textureSize(source, 0));
    vec3 sum = texture(source, uv).rgb * 4.0;
    sum += (texture(source, uv + px * vec2(-1.0, 0.0)).rgb + texture(source, uv + px * vec2(1.0, 0.0)).rgb +
            texture(source, uv + px * vec2(0.0, -1.0)).rgb + texture(source, uv + px * vec2(0.0, 1.0)).rgb) * 2.0;
    sum += texture(source, uv + px * vec2(-1.0, -1.0)).rgb + texture(source, uv + px * vec2(1.0, -1.0)).rgb +
           texture(source, uv + px * vec2(-1.0, 1.0)).rgb + texture(source, uv + px * vec2(1.0, 1.0)).rgb;
    return sum / 16.0;
}
