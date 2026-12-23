// Modified by ItsThatNova, 2026-12-23. See FORK-NOTES.md.
#include "transparentpass.hpp"

#include "water.hpp"

#include <osg/AlphaFunc>
#include <osg/BlendFunc>
#include <osg/PolygonOffset>
#include <osg/Texture2D>
#include <osg/Texture2DArray>

#include <osgUtil/RenderStage>

#include <components/sceneutil/depth.hpp>
#include <components/sceneutil/material.hpp>
#include <components/shader/shadermanager.hpp>
#include <components/stereo/multiview.hpp>
#include <components/stereo/stereomanager.hpp>

#include "vismask.hpp"

namespace MWRender
{
    TransparentDepthBinCallback::TransparentDepthBinCallback(Shader::ShaderManager& shaderManager, bool postPass)
        : mPostPass(postPass)
    {
        osg::ref_ptr<osg::Image> image = new osg::Image;
        image->allocateImage(1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE);
        image->setColor(osg::Vec4(1, 1, 1, 1), 0, 0);

        osg::ref_ptr<osg::Texture2D> dummyTexture = new osg::Texture2D(image);
        dummyTexture->setWrap(osg::Texture::WRAP_S, osg::Texture::CLAMP_TO_EDGE);
        dummyTexture->setWrap(osg::Texture::WRAP_T, osg::Texture::CLAMP_TO_EDGE);

        constexpr osg::StateAttribute::OverrideValue modeOff = osg::StateAttribute::OFF | osg::StateAttribute::OVERRIDE;
        constexpr osg::StateAttribute::OverrideValue modeOn = osg::StateAttribute::ON | osg::StateAttribute::OVERRIDE;

        const auto createStateSet = [&](bool writeNormals) {
            Shader::ShaderManager::DefineMap defines;
            Stereo::shaderStereoDefines(defines);
            defines["writeNormals"] = writeNormals ? "1" : "0";

            osg::ref_ptr<osg::StateSet> stateSet = new osg::StateSet;
            stateSet->setTextureAttribute(0, dummyTexture);
            stateSet->setAttributeAndModes(new osg::BlendFunc, modeOff);
            stateSet->setAttributeAndModes(shaderManager.getProgram("depthclipped", defines), modeOn);
            stateSet->setAttributeAndModes(new SceneUtil::AutoDepth, modeOn);
            return stateSet;
        };
        mStateSet = createStateSet(false);
        mNormalStateSet = createStateSet(true);

        // Draws into the multisampled scene buffers, whose depth must stay as it is. The offset makes up for drivers
        // that compute the depth of the same object differently in another shader. Objects with an offset keep theirs.
        mMsaaNormalStateSet = createStateSet(true);
        mMsaaNormalStateSet->setAttributeAndModes(
            new SceneUtil::AutoDepth(osg::Depth::LEQUAL, 0.0, 1.0, false), modeOn);
        const float offset = SceneUtil::AutoDepth::isReversed() ? 1.f : -1.f;
        mMsaaNormalStateSet->setAttributeAndModes(new osg::PolygonOffset(offset, offset), osg::StateAttribute::ON);
    }

    void TransparentDepthBinCallback::drawImplementation(
        osgUtil::RenderBin* bin, osg::RenderInfo& renderInfo, osgUtil::RenderLeaf*& previous)
    {
        osg::State& state = *renderInfo.getState();

        bool validFbo = false;
        unsigned int frameId = state.getFrameStamp()->getFrameNumber() % 2;

        const auto& fbo = mFbo[frameId];
        const auto& msaaFbo = mMsaaFbo[frameId];
        const auto& opaqueFbo = mOpaqueFbo[frameId];

        if (bin->getStage()->getMultisampleResolveFramebufferObject()
            && bin->getStage()->getMultisampleResolveFramebufferObject() == fbo)
            validFbo = true;
        else if (bin->getStage()->getFrameBufferObject()
            && (bin->getStage()->getFrameBufferObject() == fbo || bin->getStage()->getFrameBufferObject() == msaaFbo))
            validFbo = true;

        if (!validFbo)
        {
            bin->drawImplementation(renderInfo, previous);
            return;
        }

        msaaFbo ? msaaFbo->apply(state, osg::FrameBufferObject::DRAW_FRAMEBUFFER)
                : fbo->apply(state, osg::FrameBufferObject::DRAW_FRAMEBUFFER);

        // draws scene into primary attachments
        bin->drawImplementation(renderInfo, previous);

        if (!mPostPass)
            return;

        // Blended objects do not write normals when they are drawn, as those would be blended too. Without the normals
        // written here, post-processing would combine the depth of such an object with the normals of what is behind.
        const auto& normalFbo = mNormalFbo[frameId];
        const bool normalsWithDepth = normalFbo && !msaaFbo;
        (normalsWithDepth ? normalFbo : opaqueFbo)->apply(state, osg::FrameBufferObject::DRAW_FRAMEBUFFER);

        // draw transparent post-pass to populate a postprocess friendly depth texture with alpha-clipped geometry
        drawPostPass(bin, renderInfo, previous, normalsWithDepth ? mNormalStateSet : mStateSet);

        // With antialiasing the normals are resolved after the whole scene is drawn, so add these before that happens.
        if (normalFbo && msaaFbo)
        {
            normalFbo->apply(state, osg::FrameBufferObject::DRAW_FRAMEBUFFER);
            drawPostPass(bin, renderInfo, previous, mMsaaNormalStateSet);
        }

        msaaFbo ? msaaFbo->apply(state, osg::FrameBufferObject::DRAW_FRAMEBUFFER)
                : fbo->apply(state, osg::FrameBufferObject::DRAW_FRAMEBUFFER);
        state.checkGLErrors("after TransparentDepthBinCallback::drawImplementation");
    }

    void TransparentDepthBinCallback::drawPostPass(osgUtil::RenderBin* bin, osg::RenderInfo& renderInfo,
        osgUtil::RenderLeaf*& previous, osg::StateSet* stateSet) const
    {
        osg::State& state = *renderInfo.getState();

        unsigned int numToPop = previous ? osgUtil::StateGraph::numToPop(previous->_parent) : 0;
        if (numToPop > 1)
            numToPop--;
        unsigned int insertStateSetPosition = state.getStateSetStackSize() - numToPop;

        state.insertStateSet(insertStateSetPosition, stateSet);
        // RenderLeaf::render only applies the state if the state graph changes, so the first object would be drawn with
        // its ordinary shader if it shares the graph of the last one drawn.
        if (previous)
            state.apply(previous->_parent->getStateSet());
        for (auto rit = bin->getRenderLeafList().begin(); rit != bin->getRenderLeafList().end(); rit++)
        {
            osgUtil::RenderLeaf* rl = *rit;
            const osg::StateSet* ss = rl->_parent->getStateSet();

            if (rl->_drawable->getNodeMask() == Mask_ParticleSystem)
                continue;

            if (mWater && rl->_drawable.get() == mWater->getDrawable())
                continue;

            if (ss->getAttribute(osg::StateAttribute::MATERIAL))
            {
                const SceneUtil::Material* mat
                    = static_cast<const SceneUtil::Material*>(ss->getAttribute(osg::StateAttribute::MATERIAL));
                if (mat->getDiffuse().a() < 0.5)
                    continue;
            }

            rl->render(renderInfo, previous);
            previous = rl;
        }
        state.removeStateSet(insertStateSetPosition);
    }
}
