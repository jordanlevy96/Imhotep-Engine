/** @file ShadowView.cpp Fits the sun's shadow map to what the camera sees. No OpenGL calls, so tests can run it. */

#include "systems/ShadowView.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace
{
    // Far plane distances are in the thousands and near ones below one, too far apart for floats.
    using Vec2 = glm::dvec2;
    using Vec3 = glm::dvec3;
    using Vec4 = glm::dvec4;
    using Mat4 = glm::dmat4;

    /// Each size the map can cover is this much larger than the one before.
    const double SIZE_STEP = std::pow(2.0, 0.25);

    /// Axes of the sun's view: x and y across the map, z along the light.
    struct SunAxes
    {
        Vec3 x, y, z;

        explicit SunAxes(const Vec3 &direction) : z(glm::normalize(direction))
        {
            const Vec3 helper = std::abs(z.y) < 0.99 ? Vec3(0, 1, 0) : Vec3(0, 0, 1);
            x = glm::normalize(glm::cross(helper, z));
            y = glm::cross(z, x);
        }

        Vec3 ToSun(const Vec3 &world) const { return {glm::dot(x, world), glm::dot(y, world), glm::dot(z, world)}; }
    };

    struct Box
    {
        Vec3 min = Vec3(std::numeric_limits<double>::infinity());
        Vec3 max = Vec3(-std::numeric_limits<double>::infinity());

        void Add(const Vec3 &point, double radius = 0.0)
        {
            min = glm::min(min, point - radius);
            max = glm::max(max, point + radius);
        }
    };

    /// The camera's view volume as planes that point inward, xyz of unit length: left, right, bottom, top, near, far.
    std::array<Vec4, 6> CameraPlanes(const Mat4 &worldToCamera)
    {
        const Mat4 rows = glm::transpose(worldToCamera);
        std::array<Vec4, 6> planes = {rows[3] + rows[0], rows[3] - rows[0], rows[3] + rows[1],
                                      rows[3] - rows[1], rows[3] + rows[2], rows[3] - rows[2]};
        for (Vec4 &plane : planes)
        {
            plane /= glm::length(Vec3(plane));
        }
        return planes;
    }

    double Distance(const Vec4 &plane, const Vec3 &point)
    {
        return glm::dot(Vec3(plane), point) + plane.w;
    }

    /**
     * The one place that knows how the graphics API counts depth and map coordinates. OpenGL draws depth -1 to 1 and
     * reads 0 to 1, both with y up. An API that draws depth 0 to 1, or has y down in the map, changes only this.
     */
    void SetMatrices(ShadowView &view, const SunAxes &axes, const Vec2 &center, double size, double nearest,
                     double farthest)
    {
        const Vec3 scale(2.0 / size, 2.0 / size, 2.0 / (farthest - nearest));
        const Vec3 middle(center, (nearest + farthest) * 0.5);

        Mat4 worldToClip(1.0);
        for (int axis = 0; axis < 3; ++axis)
        {
            const Vec3 row = (axis == 0 ? axes.x : axis == 1 ? axes.y : axes.z) * scale[axis];
            worldToClip[0][axis] = row.x;
            worldToClip[1][axis] = row.y;
            worldToClip[2][axis] = row.z;
            worldToClip[3][axis] = -middle[axis] * scale[axis];
        }
        const Mat4 clipToMap = glm::scale(glm::translate(Mat4(1.0), Vec3(0.5)), Vec3(0.5));

        view.worldToClip = glm::mat4(worldToClip);
        view.worldToMap = glm::mat4(clipToMap * worldToClip);
    }
}

std::optional<ShadowView> ShadowView::Fit(const std::vector<ShadowObject> &objects, const glm::mat4 &worldToCamera,
                                          const glm::vec3 &sunDirection, int mapSize,
                                          std::optional<float> groundHeight)
{
    const SunAxes axes{Vec3(sunDirection)};
    const Mat4 camera(worldToCamera);
    const std::array<Vec4, 6> planes = CameraPlanes(camera);
    const Vec4 &nearPlane = planes[4];
    const Vec4 &farPlane = planes[5];

    // What the camera sees, from the sun.
    Box seen;
    double depth = 0.0;
    bool any = false;
    const auto inView = [&](const Vec3 &center, double radius)
    {
        return std::none_of(planes.begin(), planes.end(),
                            [&](const Vec4 &plane) { return Distance(plane, center) < -radius; });
    };
    for (const ShadowObject &object : objects)
    {
        const Vec3 center(object.center);
        const double radius = object.radius;
        // A shadow on the ground lies at the same place on the map as the object that casts it.
        if (inView(center, radius))
        {
            any = true;
            seen.Add(axes.ToSun(center), radius);
            depth = std::max(depth, Distance(nearPlane, center) + radius);
        }
        const double drop = groundHeight ? center.y - *groundHeight : 0.0;
        if (object.casts && groundHeight && axes.z.y < -0.01 && drop > -radius)
        {
            const Vec3 spot = center + axes.z * (drop / -axes.z.y);
            const double spotRadius = radius / -axes.z.y; // A slanted light stretches the shadow.
            if (inView(spot, spotRadius))
            {
                any = true;
                seen.Add(axes.ToSun(center), radius);
                depth = std::max(depth, Distance(nearPlane, spot) + spotRadius);
            }
        }
    }
    if (!any)
    {
        return std::nullopt;
    }

    // The camera's view volume up to the farthest of those objects, from the sun. A long floor is cut down to it.
    const Mat4 cameraToWorld = glm::inverse(camera);
    Box volume;
    for (const double x : {-1.0, 1.0})
    {
        for (const double y : {-1.0, 1.0})
        {
            const Vec4 start = cameraToWorld * Vec4(x, y, -1.0, 1.0);
            const Vec4 end = cameraToWorld * Vec4(x, y, 1.0, 1.0);
            const Vec3 from = Vec3(start) / start.w;
            const Vec3 to = Vec3(end) / end.w;
            const double whole = Distance(nearPlane, from) + Distance(farPlane, from);
            volume.Add(axes.ToSun(from));
            volume.Add(axes.ToSun(glm::mix(from, to, glm::clamp(depth / whole, 0.0, 1.0))));
        }
    }
    const Vec3 low = glm::max(seen.min, volume.min);
    const Vec3 high = glm::min(seen.max, volume.max);
    if (low.x >= high.x || low.y >= high.y)
    {
        return std::nullopt; // Next to the view, though not outside any single plane.
    }

    // A square in steps of size, placed on whole pixels.
    const double needed = std::max(high.x - low.x, high.y - low.y) * mapSize / (mapSize - 2.0 * MARGIN);
    const double size = std::pow(SIZE_STEP, std::ceil(std::log(needed) / std::log(SIZE_STEP)));
    const double pixel = size / mapSize;
    const Vec2 center = glm::round(Vec2(low + high) * 0.5 / pixel) * pixel;

    // Everything between the sun and what the camera sees can cast into it.
    ShadowView view;
    view.pixelSize = static_cast<float>(pixel);
    double nearest = low.z;
    for (std::size_t i = 0; i < objects.size(); ++i)
    {
        const Vec3 position = axes.ToSun(Vec3(objects[i].center));
        const double radius = objects[i].radius;
        const double reach = size * 0.5 + radius;
        if (objects[i].casts && std::abs(position.x - center.x) < reach && std::abs(position.y - center.y) < reach &&
            position.z - radius < high.z)
        {
            nearest = std::min(nearest, position.z - radius);
            view.casters.push_back(i);
        }
    }

    // Room for one more pixel in depth keeps flat objects off the ends.
    SetMatrices(view, axes, center, size, nearest - pixel, high.z + pixel);
    return view;
}
