// Modified by ItsThatNova, 2026-12-23. See FORK-NOTES.md.
#ifndef OPENMW_MWRENDER_TRANSPARENTPASS_H
#define OPENMW_MWRENDER_TRANSPARENTPASS_H

#include <array>
#include <memory>
#include <osg/FrameBufferObject>
#include <osg/StateSet>

#include <osgUtil/RenderBin>

namespace Shader
{
    class ShaderManager;
}

namespace Stereo
{
    class MultiviewFramebufferResolve;
}

namespace MWRender
{
    class Water;

    class TransparentDepthBinCallback : public osgUtil::RenderBin::DrawCallback
    {
    public:
        TransparentDepthBinCallback(Shader::ShaderManager& shaderManager, bool postPass);

        void setWater(const Water* water) { mWater = water; }

        void drawImplementation(
            osgUtil::RenderBin* bin, osg::RenderInfo& renderInfo, osgUtil::RenderLeaf*& previous) override;

        std::array<osg::ref_ptr<osg::FrameBufferObject>, 2> mFbo;
        std::array<osg::ref_ptr<osg::FrameBufferObject>, 2> mMsaaFbo;
        std::array<osg::ref_ptr<osg::FrameBufferObject>, 2> mOpaqueFbo;
        /// Holds the normals post-processing reads, with the depth buffer of mMsaaFbo if there is one, otherwise with
        /// that of mOpaqueFbo. Null if the normals are not needed.
        std::array<osg::ref_ptr<osg::FrameBufferObject>, 2> mNormalFbo;

        std::array<std::unique_ptr<Stereo::MultiviewFramebufferResolve>, 2> mMultiviewResolve;

    private:
        void drawPostPass(osgUtil::RenderBin* bin, osg::RenderInfo& renderInfo, osgUtil::RenderLeaf*& previous,
            osg::StateSet* stateSet) const;

        osg::ref_ptr<osg::StateSet> mStateSet;
        osg::ref_ptr<osg::StateSet> mNormalStateSet;
        osg::ref_ptr<osg::StateSet> mMsaaNormalStateSet;
        bool mPostPass;
        const Water* mWater = nullptr;
    };

}

#endif
