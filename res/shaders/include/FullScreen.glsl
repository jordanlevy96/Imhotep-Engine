// Vertex section of a full-screen pass: one triangle that covers the viewport. Draw 3 vertices with an empty VAO.

out vec2 uv; // 0 to 1 across the picture

void main()
{
    vec2 corner = vec2((gl_VertexID == 1) ? 2.0 : 0.0, (gl_VertexID == 2) ? 2.0 : 0.0);
    uv = corner;
    gl_Position = vec4(corner * 2.0 - 1.0, 0.0, 1.0);
}
