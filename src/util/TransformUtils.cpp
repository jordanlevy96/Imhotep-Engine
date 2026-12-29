#include "util/TransformUtils.h"

#include "controllers/Registry.h"

static Registry *registry = &Registry::GetInstance();

void TransformUtils::translate(EntityID entity, const glm::vec3 &translation)
{
    Transform &transform = registry->GetComponent<Transform>(entity);
    HierarchyComponent hc = registry->GetComponent<HierarchyComponent>(entity);
    transform.Pos += translation;

    for (EntityID childId : hc.Children)
    {
        TransformUtils::translate(childId, translation);
    }
}

void TransformUtils::move_to(EntityID entity, const glm::vec3 &newPos)
{
    Transform transform = registry->GetComponent<Transform>(entity);
    glm::vec3 difference = newPos - transform.Pos;
    translate(entity, difference);
}

void TransformUtils::rotate(EntityID entity, float angle, const glm::vec3 &axis)
{
    glm::quat deltaRotation = glm::angleAxis(glm::radians(angle), glm::normalize(axis));
    Transform &transform = registry->GetComponent<Transform>(entity);
    transform.Rotation = glm::normalize(deltaRotation * transform.Rotation);

    HierarchyComponent hc = registry->GetComponent<HierarchyComponent>(entity);

    for (EntityID childId : hc.Children)
    {
        Transform &childTransform = registry->GetComponent<Transform>(childId);

        // Assuming parent's position is the rotation pivot for the entire composite entity
        glm::vec3 relativePos = childTransform.Pos - transform.Pos;
        glm::quat rotatedPos = deltaRotation * glm::quat(0.0f, relativePos.x, relativePos.y, relativePos.z) * glm::conjugate(deltaRotation);
        childTransform.Pos = transform.Pos + glm::vec3(rotatedPos.x, rotatedPos.y, rotatedPos.z);

        TransformUtils::rotate(childId, angle, axis);
    }
}

glm::mat4 TransformUtils::calculateMatrix(Transform transform)
{
    glm::mat4 translation = glm::translate(glm::mat4(1.0f), transform.Pos);
    glm::mat4 rotation = glm::toMat4(transform.Rotation);
    glm::mat4 scaling = glm::scale(glm::mat4(1.0f), transform.Scale);

    return translation * rotation * scaling;
}

float TransformUtils::calculateMaxStretch(const glm::mat4 &world)
{
    // The squared stretch is the largest eigenvalue of this symmetric matrix, and no eigenvalue exceeds a row's sum of
    // absolute values. Without slant the matrix is diagonal, so the bound is exact.
    const glm::mat3 axes(world);
    const glm::mat3 squared = glm::transpose(axes) * axes;
    float largest = 0.0f;
    for (int row = 0; row < 3; ++row)
    {
        const glm::vec3 values = glm::abs(squared[row]);
        largest = glm::max(largest, values.x + values.y + values.z);
    }
    return glm::sqrt(largest);
}

glm::mat3 TransformUtils::calculateNormalMatrix(const glm::mat4 &world)
{
    const glm::vec3 x(world[0]);
    const glm::vec3 y(world[1]);
    const glm::vec3 z(world[2]);

    // The cofactor matrix is the inverse transpose times the determinant.
    const glm::mat3 cofactor(glm::cross(y, z), glm::cross(z, x), glm::cross(x, y));
    return glm::dot(x, cofactor[0]) < 0.0f ? -cofactor : cofactor;
}
