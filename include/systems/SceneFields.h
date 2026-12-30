/** @file SceneFields.h Reads the blocks of a scene file strictly. No OpenGL, so tools can use it too. */
#pragma once

#include <glm/glm.hpp>

#include <cmath>
#include <initializer_list>
#include <string>

namespace YAML
{
    class Node;
}

/**
 * A typing mistake in a scene file must not silently leave a default in place, so each of these throws a
 * YAML::Exception, with the line, for an unknown field or a value it can't use. @p name is what the message calls it.
 */
namespace SceneFields
{
    void RequireMapOf(const YAML::Node &node, const std::string &name, std::initializer_list<const char *> fields);

    /// Leaves @p value as it is if there is no such field.
    void Read(const YAML::Node &node, const std::string &name, float &value, float min = -INFINITY, float max = INFINITY);
    void Read(const YAML::Node &node, const std::string &name, int &value, int min, int max);
    void Read(const YAML::Node &node, const std::string &name, bool &value);

    /// A map of x, y and z, each of them optional
    void ReadVector(const YAML::Node &node, const std::string &name, glm::vec3 &value);
}
