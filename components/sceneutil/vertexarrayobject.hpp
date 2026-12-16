#ifndef OPENMW_COMPONENTS_SCENEUTIL_VERTEXARRAYOBJECT_H
#define OPENMW_COMPONENTS_SCENEUTIL_VERTEXARRAYOBJECT_H

#include <osg/Geometry>
#include <osg/GraphicsContext>
#include <osg/GraphicsThread>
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

    /// Releases the vertex array object a geometry already has before making a new one.
    /// osg::Geometry::compileGLObjects always makes one and drops the previous one without deleting it. That happens
    /// when a geometry is drawn before it is compiled, or compiled more than once.
    class VertexArrayObjectCreateCallback : public osg::Drawable::CreateVertexArrayStateCallback
    {
    public:
        VertexArrayObjectCreateCallback() = default;
        VertexArrayObjectCreateCallback(const VertexArrayObjectCreateCallback& copy, const osg::CopyOp& copyop)
            : osg::Object(copy, copyop)
            , osg::Drawable::CreateVertexArrayStateCallback(copy, copyop)
        {
        }

        META_Object(SceneUtil, VertexArrayObjectCreateCallback)

        osg::VertexArrayState* createVertexArrayStateImplementation(
            osg::RenderInfo& renderInfo, const osg::Drawable* drawable) const override
        {
            const osg::ref_ptr<osg::VertexArrayState>& previous
                = drawable->getVertexArrayStateList()[renderInfo.getContextID()];
            if (previous.valid())
                previous->release();
            return drawable->createVertexArrayStateImplementation(renderInfo);
        }
    };

    /// Makes OSG create its manager of deleted vertex array objects while no other thread uses the graphics context.
    /// Otherwise the first deletion creates it, without a lock, on whichever thread unloads a model first.
    class InitializeVertexArrayObjectsOperation : public osg::GraphicsOperation
    {
    public:
        InitializeVertexArrayObjectsOperation()
            : osg::GraphicsOperation("InitializeVertexArrayObjectsOperation", false)
        {
        }

        void operator()(osg::GraphicsContext* graphicsContext) override
        {
            // Has no OpenGL object, so there is nothing to delete
            const osg::ref_ptr<osg::VertexArrayState> empty = new osg::VertexArrayState(graphicsContext->getState());
            empty->release();
        }
    };

    /// @note Do not replace the draw callback of the geometry afterwards: the vertex array object would stay bound.
    /// Call disableVertexArrayObject first.
    inline void enableVertexArrayObject(osg::Geometry& geometry)
    {
        static const osg::ref_ptr<VertexArrayObjectDrawCallback> drawCallback = new VertexArrayObjectDrawCallback;
        static const osg::ref_ptr<VertexArrayObjectCreateCallback> createCallback = new VertexArrayObjectCreateCallback;
        geometry.setUseVertexArrayObject(true);
        geometry.setDrawCallback(drawCallback.get());
        geometry.setCreateVertexArrayStateCallback(createCallback.get());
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
        geometry.setCreateVertexArrayStateCallback(nullptr);
    }
}

#endif
