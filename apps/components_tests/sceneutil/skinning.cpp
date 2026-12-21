#include <components/sceneutil/morphgeometry.hpp>
#include <components/sceneutil/riggeometry.hpp>
#include <components/sceneutil/skeleton.hpp>

#include <gtest/gtest.h>

#include <osg/MatrixTransform>
#include <osgUtil/CullVisitor>
#include <osgUtil/UpdateVisitor>

#include <cmath>
#include <string>
#include <vector>

namespace
{
    using namespace SceneUtil;

    // Remembers the geometry handed over for drawing.
    class DrawnGeometryVisitor : public osgUtil::CullVisitor
    {
    public:
        using osgUtil::CullVisitor::apply;
        void apply(osg::Geometry& geometry) override { mDrawn = &geometry; }

        osg::Geometry* mDrawn = nullptr;
    };

    osg::Geometry* cull(osg::Drawable& drawable, unsigned int frame)
    {
        osg::ref_ptr<DrawnGeometryVisitor> visitor = new DrawnGeometryVisitor;
        visitor->setTraversalNumber(frame);
        visitor->pushViewport(new osg::Viewport(0, 0, 64, 64));
        visitor->pushProjectionMatrix(new osg::RefMatrix);
        visitor->pushModelViewMatrix(new osg::RefMatrix, osg::Transform::ABSOLUTE_RF);
        drawable.accept(*visitor);
        return visitor->mDrawn;
    }

    osg::Matrixf makeMatrix(float angle, const osg::Vec3f& axis, const osg::Vec3f& translation, float scale)
    {
        osg::Matrixf result = osg::Matrixf::scale(scale, scale, scale) * osg::Matrixf::rotate(angle, axis);
        result.setTrans(translation);
        return result;
    }

    struct SkinningTest : testing::Test
    {
        const osg::Matrixf mBoneMatrices[2] = {
            makeMatrix(0.7f, osg::Vec3f(1, 2, 3), osg::Vec3f(10, -4, 2), 1.f),
            makeMatrix(-1.9f, osg::Vec3f(3, 0, 1), osg::Vec3f(-7, 5, 30), 1.2f),
        };
        const osg::Matrixf mInvBindMatrices[2] = {
            makeMatrix(0.3f, osg::Vec3f(0, 1, 1), osg::Vec3f(1, 2, 3), 1.f),
            makeMatrix(2.1f, osg::Vec3f(1, 0, 0), osg::Vec3f(-6, 0, 4), 0.8f),
        };
        const osg::Matrixf mTransform = makeMatrix(0.5f, osg::Vec3f(0, 0, 1), osg::Vec3f(0.5f, -8, 1), 1.1f);
        // One bone, two bones, weights that do not add up to 1, a bone that does not exist, no bones
        const std::vector<RigGeometry::BoneWeights> mWeights = {
            { { 0, 1.f } },
            { { 0, 0.25f }, { 1, 0.75f } },
            { { 0, 0.5f }, { 1, 0.2f } },
            { { 1, 0.6f }, { 2, 0.4f } },
            {},
            { { 0, 1.f } },
        };

        osg::ref_ptr<osg::Vec3Array> mPositions = new osg::Vec3Array;
        osg::ref_ptr<osg::Vec3Array> mNormals = new osg::Vec3Array;
        osg::ref_ptr<osg::Vec4Array> mTangents = new osg::Vec4Array;
        osg::ref_ptr<osg::Geometry> mSource = new osg::Geometry;
        osg::ref_ptr<Skeleton> mSkeleton = new Skeleton;
        osg::ref_ptr<RigGeometry> mRig = new RigGeometry;

        void SetUp() override
        {
            for (std::size_t i = 0; i < mWeights.size(); ++i)
            {
                const float value = static_cast<float>(i);
                mPositions->push_back(osg::Vec3f(value * 3 + 1, 20 - value * 7, value * value));
                mNormals->push_back(osg::Vec3f(std::cos(value), std::sin(value), 0));
                mTangents->push_back(osg::Vec4f(0, std::cos(value), std::sin(value), i % 2 == 0 ? 1.f : -1.f));
            }
            mSource->setVertexArray(mPositions);
            mSource->setNormalArray(mNormals, osg::Array::BIND_PER_VERTEX);
            mSource->setTexCoordArray(7, mTangents, osg::Array::BIND_PER_VERTEX);

            std::vector<RigGeometry::BoneInfo> bones(3);
            for (std::size_t i = 0; i < 2; ++i)
            {
                bones[i].mName = "bone" + std::to_string(i);
                bones[i].mInvBindMatrix = mInvBindMatrices[i];
                osg::ref_ptr<osg::MatrixTransform> node = new osg::MatrixTransform(mBoneMatrices[i]);
                node->setName(bones[i].mName);
                mSkeleton->addChild(node);
            }
            bones[2].mName = "missing";

            mRig->setName("shape");
            mRig->setSourceGeometry(mSource);
            mRig->setBoneInfo(std::move(bones));
            mRig->setInfluences(mWeights);
            mRig->setTransform(osg::Matrixf(mTransform));
            mSkeleton->addChild(mRig);
        }

        osg::Geometry* cullRig(unsigned int frame, Skeleton::ActiveType active = Skeleton::Active)
        {
            mSkeleton->setActive(active);
            osg::ref_ptr<osgUtil::UpdateVisitor> update = new osgUtil::UpdateVisitor;
            update->setTraversalNumber(frame);
            mSkeleton->accept(*update);
            return cull(*mRig, frame);
        }
    };

    TEST_F(SkinningTest, rigGeometryShouldMatchMatrixMath)
    {
        const osg::Geometry* const drawn = cullRig(1);
        ASSERT_NE(drawn, nullptr);
        const auto& positions = static_cast<const osg::Vec3Array&>(*drawn->getVertexArray());
        const auto& normals = static_cast<const osg::Vec3Array&>(*drawn->getNormalArray());
        const auto& tangents = static_cast<const osg::Vec4Array&>(*drawn->getTexCoordArray(7));
        ASSERT_EQ(positions.size(), mWeights.size());

        for (std::size_t i = 0; i < mWeights.size(); ++i)
        {
            osg::Vec3f position = (*mPositions)[i];
            osg::Vec3f normal = (*mNormals)[i];
            osg::Vec3f tangent((*mTangents)[i].x(), (*mTangents)[i].y(), (*mTangents)[i].z());
            // Vertices without bones stay as they are.
            if (!mWeights[i].empty())
            {
                osg::Matrixf matrix(0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1);
                for (const auto& [bone, weight] : mWeights[i])
                {
                    if (bone == 2)
                        continue;
                    const osg::Matrixf boneMatrix = mInvBindMatrices[bone] * mBoneMatrices[bone];
                    for (int row = 0; row < 4; ++row)
                        for (int column = 0; column < 3; ++column)
                            matrix(row, column) += boneMatrix(row, column) * weight;
                }
                matrix *= mTransform;
                position = matrix.preMult(position);
                normal = osg::Matrixf::transform3x3(normal, matrix);
                tangent = osg::Matrixf::transform3x3(tangent, matrix);
            }
            for (int axis = 0; axis < 3; ++axis)
            {
                EXPECT_NEAR(positions[i][axis], position[axis], 1e-4f) << "vertex " << i << " axis " << axis;
                EXPECT_NEAR(normals[i][axis], normal[axis], 1e-5f) << "vertex " << i << " axis " << axis;
                EXPECT_NEAR(tangents[i][axis], tangent[axis], 1e-5f) << "vertex " << i << " axis " << axis;
            }
            EXPECT_EQ(tangents[i].w(), (*mTangents)[i].w()) << "vertex " << i;
        }
    }

    TEST_F(SkinningTest, rigGeometryShouldNotRewriteCopyDrawnInPreviousFrame)
    {
        cullRig(1);
        const osg::Geometry* const updated = cullRig(2);
        const osg::Geometry* const idle = cullRig(3, Skeleton::Inactive);
        EXPECT_EQ(idle, updated);
        EXPECT_NE(cullRig(4), idle);
    }

    TEST_F(SkinningTest, rigGeometryShouldKeepCopyWithinFrame)
    {
        cullRig(1);
        const osg::Geometry* const first = cullRig(2);
        EXPECT_EQ(cull(*mRig, 2), first);
    }

    TEST_F(SkinningTest, morphGeometryShouldNotRewriteCopyDrawnInPreviousFrame)
    {
        osg::ref_ptr<MorphGeometry> morph = new MorphGeometry;
        morph->setSourceGeometry(mSource);
        morph->addMorphTarget(mPositions, 1.f);
        morph->addMorphTarget(mNormals, 0.5f);

        const osg::Geometry* const updated = cull(*morph, 2);
        const osg::Geometry* const idle = cull(*morph, 3);
        EXPECT_EQ(idle, updated);
        morph->dirty();
        EXPECT_NE(cull(*morph, 4), idle);
    }
}
