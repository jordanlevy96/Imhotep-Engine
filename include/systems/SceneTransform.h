/** @file SceneTransform.h The `transform` block of a scene object, read the same way by the game and the editor. */
#pragma once

#include "components/Transform.h"

namespace YAML
{
    class Node;
}

/**
 * Where a scene file puts an object. Every group and every value in one is optional:
 * @code{.yaml}
 * transform:
 *   pos: { x: 0, y: 2, z: 0 }
 *   rotation: { x: 0, y: 45, z: 0 }  # degrees, see FromDegrees()
 *   scale: { x: 1, y: 1, z: 1 }
 *   color: { r: 1, g: 1, b: 1, a: 1 }
 * @endcode
 */
namespace SceneTransform
{
    /// Turns around the X axis first, then around Y, then around Z. The axes are the world's and don't turn along.
    /// A positive angle turns counterclockwise for someone the axis points at.
    glm::quat FromDegrees(const glm::vec3 &degrees);

    /// Back from FromDegrees(). Of the angles that give the same rotation, those that turn least around X and Z.
    glm::vec3 ToDegrees(const glm::quat &rotation);

    /// Puts what the block says into @p transform and leaves the rest as it is.
    /// @throws YAML::Exception for a value that isn't a number
    void Read(const YAML::Node &authored, Transform &transform);
}
