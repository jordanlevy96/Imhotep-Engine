/**
 * @file InstanceBuffer.h
 * @brief Per-object data on the graphics card, for drawing one mesh many times in one call
 */

#pragma once

#include <glad/glad.h>

#include <cstddef>
#include <vector>

class Mesh;

/**
 * @brief Vertex buffer that moves on once per object instead of once per vertex
 *
 * @code
 * struct Item { glm::vec4 color; };
 * InstanceBuffer buffer(sizeof(Item), {{11, 4, offsetof(Item, color)}}); // layout (location = 11) in vec4
 * buffer.Upload(items.data(), items.size());
 * buffer.Draw(mesh, 0, items.size());                                    // with the shader in use
 * @endcode
 *
 * @note Main thread with a current OpenGL context only, except for the constructor. Call Shutdown() before the context
 *       goes away.
 */
class InstanceBuffer
{
public:
    /// One shader input of 1 to 4 floats. A matrix takes one per column, at consecutive locations.
    struct Attribute
    {
        GLuint location;
        GLint floats;
        std::size_t offset; ///< Bytes from the start of the object's data
    };

    InstanceBuffer(std::size_t bytesPerObject, std::vector<Attribute> attributes);

    /// Replace the buffer's contents
    void Upload(const void *objects, std::size_t count);

    /// Draw the mesh once for each of `count` uploaded objects, from `first`
    void Draw(const Mesh &mesh, std::size_t first, std::size_t count) const;

    void Shutdown();

private:
    std::size_t m_bytesPerObject;
    std::vector<Attribute> m_attributes;
    GLuint m_buffer = 0;
};
