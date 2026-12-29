// The same place always gives the same number, 0 to 1.
float Random(vec2 at)
{
    return fract(sin(dot(at, vec2(12.9898, 78.233))) * 43758.5453);
}
