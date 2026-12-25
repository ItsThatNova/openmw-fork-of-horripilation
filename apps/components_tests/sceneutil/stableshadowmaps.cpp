// Added by ItsThatNova, 2026-12-24. See FORK-NOTES.md.
#include <components/sceneutil/stableshadowmaps.hpp>

#include <gtest/gtest.h>

#include <cmath>

namespace
{
    using namespace SceneUtil;

    constexpr int sResolution = 1024;

    osg::Vec3d getSunDirection(double orbit)
    {
        osg::Vec3d direction(-400.0 * orbit, 75.0, -100.0);
        direction.normalize();
        return direction;
    }

    osg::Vec3d toTexels(const osg::Vec3d& point, const osg::Matrixd& matrix)
    {
        return point * matrix * (0.5 * sResolution);
    }

    double distanceToWhole(double value)
    {
        return std::abs(value - std::round(value));
    }

    struct SliceParams
    {
        double mNear;
        double mFar;
    };

    class StableShadowMapsSliceTest : public testing::TestWithParam<SliceParams>
    {
    };

    TEST_P(StableShadowMapsSliceTest, shouldCoverTheSliceInEveryDirection)
    {
        const auto [zNear, zFar] = GetParam();
        const osg::Matrixd projection = osg::Matrixd::perspective(60.0, 16.0 / 9.0, 1.0, 8192.0);
        const ViewSliceSphere sphere = getViewSliceSphere(projection, zNear, zFar);
        const double y = std::tan(osg::DegreesToRadians(30.0));
        const double x = y * 16.0 / 9.0;
        osg::Vec3d gridPoint;
        for (int i = 0; i < 200; ++i)
        {
            const osg::Vec3d eye(150000.0 + 37.3 * i, -98000.0 - 11.9 * i, 500.0);
            const osg::Matrixd view = osg::Matrixd::lookAt(
                eye, eye + osg::Vec3d(std::cos(i * 0.1), std::sin(i * 0.1), std::sin(i * 0.37)), osg::Vec3d(0, 0, 1));
            const osg::Matrixd toWorld = osg::Matrixd::inverse(view);
            const osg::Matrixd matrix = makeStableShadowMatrix(getSunDirection(i * 0.01 - 1.0),
                osg::Vec3d(0, 0, -sphere.mDistance) * toWorld, sphere.mRadius, sResolution, gridPoint);
            for (const double distance : { zNear, zFar })
                for (const double signX : { -1.0, 1.0 })
                    for (const double signY : { -1.0, 1.0 })
                    {
                        const osg::Vec3d corner
                            = osg::Vec3d(signX * x * distance, signY * y * distance, -distance) * toWorld * matrix;
                        // Three texels of the border are left for soft edges.
                        const double limit = 1.0 - 2.0 * 3.0 / sResolution;
                        EXPECT_LE(std::abs(corner.x()), limit);
                        EXPECT_LE(std::abs(corner.y()), limit);
                        EXPECT_LE(std::abs(corner.z()), 1.0);
                    }
        }
    }

    INSTANTIATE_TEST_SUITE_P(Slices, StableShadowMapsSliceTest,
        testing::Values(SliceParams{ 1.0, 722.0 }, SliceParams{ 2705.0, 8177.0 }, SliceParams{ 7000.0, 7001.0 }));

    TEST(StableShadowMapsTest, texelsShouldStayInPlaceWhileTheCameraMoves)
    {
        const osg::Vec3d light = getSunDirection(0.4);
        const osg::Vec3d start(150000.0, -98000.0, 500.0);
        const osg::Vec3d point = start + osg::Vec3d(120.0, 45.0, -30.0);
        osg::Vec3d gridPoint;
        const osg::Vec3d before = toTexels(point, makeStableShadowMatrix(light, start, 700.0, sResolution, gridPoint));
        for (int i = 1; i < 500; ++i)
        {
            const osg::Vec3d center = start + osg::Vec3d(3.7 * i, -1.3 * i, std::sin(i * 0.2) * 80.0);
            const osg::Vec3d after
                = toTexels(point, makeStableShadowMatrix(light, center, 700.0, sResolution, gridPoint));
            EXPECT_LT(distanceToWhole(after.x() - before.x()), 1e-5);
            EXPECT_LT(distanceToWhole(after.y() - before.y()), 1e-5);
        }
    }

    TEST(StableShadowMapsTest, turningLightShouldBarelyMoveTexelsFarFromTheWorldOrigin)
    {
        const osg::Vec3d center(150000.0, -98000.0, 500.0);
        osg::Vec3d gridPoint;
        osg::Vec3d last
            = toTexels(center, makeStableShadowMatrix(getSunDirection(0.4), center, 700.0, sResolution, gridPoint));
        for (int i = 1; i < 500; ++i)
        {
            const osg::Vec3d next = toTexels(
                center, makeStableShadowMatrix(getSunDirection(0.4 + i * 1e-5), center, 700.0, sResolution, gridPoint));
            EXPECT_LT(distanceToWhole(next.x() - last.x()), 0.01);
            EXPECT_LT(distanceToWhole(next.y() - last.y()), 0.01);
            last = next;
        }
    }

    TEST(StableShadowMapsTest, shouldRecoverFromAnInvalidGridPoint)
    {
        osg::Vec3d gridPoint(std::nan(""), 0.0, 0.0);
        const osg::Vec3d center(1.0, 2.0, 3.0);
        EXPECT_TRUE(makeStableShadowMatrix(getSunDirection(0.0), center, 700.0, sResolution, gridPoint).valid());
        EXPECT_EQ(gridPoint, center);
    }
}
