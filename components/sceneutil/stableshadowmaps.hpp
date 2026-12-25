// Added by ItsThatNova, 2026-12-24. See FORK-NOTES.md.
#ifndef OPENMW_COMPONENTS_SCENEUTIL_STABLESHADOWMAPS_H
#define OPENMW_COMPONENTS_SCENEUTIL_STABLESHADOWMAPS_H

#include <osg/Matrixd>
#include <osg/Vec3d>

namespace SceneUtil
{
    /// Smallest sphere centred on the view axis around the part of a perspective view between two distances.
    /// Its size does not depend on where the camera is or looks.
    struct ViewSliceSphere
    {
        double mDistance; ///< From the eye to the centre.
        double mRadius;
    };

    ViewSliceSphere getViewSliceSphere(const osg::Matrixd& projection, double nearDistance, double farDistance);

    /// World to clip space matrix of a directional light's shadow map around a sphere. The map's texels keep their
    /// place in the world while the sphere moves: only the light turns the map, and it moves by whole texels.
    /// @param lightDirection normalized, away from the light
    /// @param gridPoint a point on the map's texel grid, kept from one call to the next. Continuing from the last map
    /// rather than from the world's origin keeps a slowly turning light from sweeping the grid over distant places.
    osg::Matrixd makeStableShadowMatrix(const osg::Vec3d& lightDirection, const osg::Vec3d& center, double radius,
        int resolution, osg::Vec3d& gridPoint);
}

#endif
