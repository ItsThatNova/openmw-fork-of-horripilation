// Modified by ItsThatNova, 2026-12-23. See FORK-NOTES.md.
#ifndef OPENMW_COMPONENTS_SCENEUTIL_GLEXTENSIONS_H
#define OPENMW_COMPONENTS_SCENEUTIL_GLEXTENSIONS_H

#include <osg/GLExtensions>
#include <osg/GraphicsThread>

namespace SceneUtil
{
    bool glExtensionsReady();
    osg::GLExtensions& getGLExtensions();

    /// True with NVIDIA's own driver, but not with Mesa's drivers for its cards. False before GetGLExtensionsOperation.
    bool isNvidiaDriver();

    class GetGLExtensionsOperation : public osg::GraphicsOperation
    {
    public:
        GetGLExtensionsOperation();

        void operator()(osg::GraphicsContext* graphicsContext) override;
    };
}

#endif
