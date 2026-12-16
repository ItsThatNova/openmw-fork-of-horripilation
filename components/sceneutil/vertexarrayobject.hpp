#ifndef OPENMW_COMPONENTS_SCENEUTIL_VERTEXARRAYOBJECT_H
#define OPENMW_COMPONENTS_SCENEUTIL_VERTEXARRAYOBJECT_H

#include <osg/Geometry>
#include <osg/State>
#include <osg/VertexArrayState>

namespace SceneUtil
{
    /// Draws a geometry that has its own vertex array object, and leaves neither that object nor a vertex buffer bound.
    /// OSG leaves both bound, which is not safe next to drawables without a vertex array object:
    /// - a drawable with arrays in client memory would have its pointers read as offsets into the bound buffer;
    /// - buffers compiled, and vertex attribute divisors applied, between two draws would change the vertex array
    ///   object that happens to be bound.
    class VertexArrayObjectDrawCallback : public osg::Drawable::DrawCallback
    {
    public:
        VertexArrayObjectDrawCallback() = default;
        VertexArrayObjectDrawCallback(const VertexArrayObjectDrawCallback& copy, const osg::CopyOp& copyop)
            : osg::Object(copy, copyop)
            , osg::Drawable::DrawCallback(copy, copyop)
        {
        }

        META_Object(SceneUtil, VertexArrayObjectDrawCallback)

        void drawImplementation(osg::RenderInfo& renderInfo, const osg::Drawable* drawable) const override
        {
            osg::State& state = *renderInfo.getState();
            if (!state.useVertexArrayObject(drawable->getUseVertexArrayObject()))
            {
                drawable->drawImplementation(renderInfo);
                return;
            }
            osg::VertexArrayState& arrays = *state.getCurrentVertexArrayState();
            // The vertex buffer binding is not part of a vertex array object, so what it remembers may be outdated.
            arrays.setCurrentVertexBufferObject(nullptr);
            drawable->drawImplementation(renderInfo);
            arrays.unbindVertexBufferObject();
            state.unbindVertexArrayObject();
        }
    };

    inline void enableVertexArrayObject(osg::Geometry& geometry)
    {
        static const osg::ref_ptr<VertexArrayObjectDrawCallback> callback = new VertexArrayObjectDrawCallback;
        geometry.setUseVertexArrayObject(true);
        geometry.setDrawCallback(callback.get());
    }

    inline bool hasVertexArrayObjectDrawCallback(const osg::Drawable& drawable)
    {
        return dynamic_cast<const VertexArrayObjectDrawCallback*>(drawable.getDrawCallback()) != nullptr;
    }

    inline void disableVertexArrayObject(osg::Geometry& geometry)
    {
        geometry.setUseVertexArrayObject(false);
        if (hasVertexArrayObjectDrawCallback(geometry))
            geometry.setDrawCallback(nullptr);
    }
}

#endif
