/** @file InstanceBuffer.cpp Upload per-object data and draw a mesh once per object with it. */

#include "systems/InstanceBuffer.h"
#include "util/Mesh.h"

#include <utility>

InstanceBuffer::InstanceBuffer(std::size_t bytesPerObject, std::vector<Attribute> attributes)
    : m_bytesPerObject(bytesPerObject), m_attributes(std::move(attributes))
{
}

void InstanceBuffer::Upload(const void *objects, std::size_t count)
{
    if (m_buffer == 0)
    {
        glGenBuffers(1, &m_buffer);
    }
    glBindBuffer(GL_ARRAY_BUFFER, m_buffer);
    // A new buffer each time, so the card can still read the last one.
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(count * m_bytesPerObject), objects, GL_STREAM_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

void InstanceBuffer::Draw(const Mesh &mesh, std::size_t first, std::size_t count) const
{
    glBindVertexArray(mesh.VAO);
    glBindBuffer(GL_ARRAY_BUFFER, m_buffer);
    for (const Attribute &attribute : m_attributes)
    {
        // OpenGL 4.1 can't start at a later object, so the pointers do.
        const std::size_t start = first * m_bytesPerObject + attribute.offset;
        glVertexAttribPointer(attribute.location, attribute.floats, GL_FLOAT, GL_FALSE,
                              static_cast<GLsizei>(m_bytesPerObject), reinterpret_cast<const void *>(start));
        glVertexAttribDivisor(attribute.location, 1);
        glEnableVertexAttribArray(attribute.location);
    }
    glDrawElementsInstanced(GL_TRIANGLES, static_cast<GLsizei>(mesh.indices.size()), GL_UNSIGNED_INT, nullptr,
                            static_cast<GLsizei>(count));
    // The mesh's own setup stays as it was, for code that draws it without this buffer.
    for (const Attribute &attribute : m_attributes)
    {
        glDisableVertexAttribArray(attribute.location);
    }
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindVertexArray(0);
}

void InstanceBuffer::Shutdown()
{
    if (m_buffer != 0)
    {
        glDeleteBuffers(1, &m_buffer);
        m_buffer = 0;
    }
}
