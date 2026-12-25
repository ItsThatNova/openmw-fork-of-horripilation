// Added by ItsThatNova, 2026-12-24. See FORK-NOTES.md.
#include "stableshadowmaps.hpp"

#include <algorithm>
#include <cmath>

namespace SceneUtil
{
    namespace
    {
        // Room at each side for the movement within a texel and for soft shadow edges.
        constexpr int sBorderTexels = 4;
    }

    ViewSliceSphere getViewSliceSphere(const osg::Matrixd& projection, double nearDistance, double farDistance)
    {
        double left, right, bottom, top, zNear, zFar;
        projection.getFrustum(left, right, bottom, top, zNear, zFar);
        const double x = std::max(std::abs(left), std::abs(right)) / zNear;
        const double y = std::max(std::abs(bottom), std::abs(top)) / zNear;
        const double cornerSlope2 = x * x + y * y;

        // Equally far from the near and the far corners, or at the far plane if that is closer.
        const double distance = std::min(farDistance, 0.5 * (nearDistance + farDistance) * (1.0 + cornerSlope2));
        const double toFar = farDistance - distance;
        return { distance, std::sqrt(toFar * toFar + cornerSlope2 * farDistance * farDistance) };
    }

    osg::Matrixd makeStableShadowMatrix(const osg::Vec3d& lightDirection, const osg::Vec3d& center, double radius,
        int resolution, osg::Vec3d& gridPoint)
    {
        // The sun's path stays away from the y axis, so the map turns no more than the light does.
        const osg::Vec3d reference = std::abs(lightDirection.y()) < 0.99 ? osg::Vec3d(0, 1, 0) : osg::Vec3d(1, 0, 0);
        osg::Vec3d side = lightDirection ^ reference;
        side.normalize();
        const osg::Vec3d up = side ^ lightDirection;

        const double texels = std::max(resolution, 4 * sBorderTexels);
        const double halfSize = radius * texels / (texels - 2 * sBorderTexels);
        const double texelSize = 2.0 * halfSize / texels;

        const osg::Vec3d offset = center - gridPoint;
        const double moveSide = std::round(offset * side / texelSize) * texelSize;
        const double moveUp = std::round(offset * up / texelSize) * texelSize;
        const osg::Vec3d moved
            = gridPoint + side * moveSide + up * moveUp + lightDirection * (offset * lightDirection);
        gridPoint = moved.valid() ? moved : center;

        return osg::Matrixd::lookAt(gridPoint - lightDirection * halfSize, gridPoint, up)
            * osg::Matrixd::ortho(-halfSize, halfSize, -halfSize, halfSize, 0.0, 2.0 * halfSize);
    }
}
