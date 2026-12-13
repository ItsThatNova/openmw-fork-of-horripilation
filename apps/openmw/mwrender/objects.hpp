#ifndef GAME_RENDER_OBJECTS_H
#define GAME_RENDER_OBJECTS_H

#include <atomic>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <osg/ref_ptr>

#include <components/vfs/pathutil.hpp>

#include "../mwworld/ptr.hpp"

namespace osg
{
    class Group;
}

namespace Loading
{
    class Listener;
}

namespace Resource
{
    class ResourceSystem;
}

namespace MWWorld
{
    class CellStore;
    class ESMStore;
}

namespace SceneUtil
{
    class OcclusionCuller;
    class OcclusionPlaneSet;
    class UnrefQueue;
}

namespace MWRender
{

    class Animation;
    class EarlyPlaneCollector;

    using OcclusionPlaneCache = std::map<VFS::Path::Normalized, osg::ref_ptr<SceneUtil::OcclusionPlaneSet>>;

    class Objects
    {
        using PtrAnimationMap = std::map<const MWWorld::LiveCellRefBase*, std::unique_ptr<Animation>>;

        typedef std::map<const MWWorld::CellStore*, osg::ref_ptr<osg::Group>> CellMap;
        CellMap mCellSceneNodes;
        PtrAnimationMap mObjects;
        osg::ref_ptr<osg::Group> mRootNode;
        Resource::ResourceSystem* mResourceSystem;
        SceneUtil::UnrefQueue& mUnrefQueue;

        void insertBegin(const MWWorld::Ptr& ptr);

    public:
        Objects(Resource::ResourceSystem* resourceSystem, const osg::ref_ptr<osg::Group>& rootNode,
            SceneUtil::UnrefQueue& unrefQueue);
        ~Objects();

        /// @param allowLight If false, no lights will be created, and particles systems will be removed.
        void insertModel(const MWWorld::Ptr& ptr, const std::string& model, bool allowLight = true);

        void insertNPC(const MWWorld::Ptr& ptr);
        void insertCreature(const MWWorld::Ptr& ptr, const std::string& model, bool weaponsShields);

        Animation* getAnimation(const MWWorld::Ptr& ptr);
        const Animation* getAnimation(const MWWorld::ConstPtr& ptr) const;

        bool removeObject(const MWWorld::Ptr& ptr);
        ///< \return found?

        void removeCell(const MWWorld::CellStore* store);

        /// Updates containing cell for object rendering data
        void updatePtr(const MWWorld::Ptr& old, const MWWorld::Ptr& cur);

        static OcclusionPlaneCache precacheOcclusionPlanes(Resource::ResourceSystem& resources,
            const MWWorld::ESMStore& store, Loading::Listener& listener, const std::atomic_bool& canceled,
            bool cacheDirectionalArea, bool cacheSupplementalMeshes);
        void setOcclusionPlaneCache(OcclusionPlaneCache cache);
        osg::ref_ptr<SceneUtil::OcclusionPlaneSet> findOcclusionPlanes(
            const VFS::Path::Normalized& model, const osg::Node& node) const;

        void setOcclusionCuller(SceneUtil::OcclusionCuller* culler, float occluderMinRadius,
            float occluderMaxRadius, float occluderShrinkFactor, bool enableStaticOccluders, bool enablePlaneOccluders,
            bool enableEarlyPlanes);
        void collectEarlyOccluders(const osg::Node& sceneRoot, EarlyPlaneCollector& collector) const;

    private:
        SceneUtil::OcclusionCuller* mOcclusionCuller = nullptr;
        float mOccluderMinRadius = 300.0f;
        float mOccluderMaxRadius = 5000.0f;
        float mOccluderShrinkFactor = 0.5f;
        bool mEnableStaticOccluders = true;
        bool mEnablePlaneOccluders = false;
        bool mEnableEarlyPlanes = false;
        OcclusionPlaneCache mOcclusionPlaneCache;
        std::map<const MWWorld::CellStore*, std::vector<osg::ref_ptr<osg::Node>>> mEarlyPlaneSources;

        void registerEarlyPlaneSource(const MWWorld::Ptr& ptr);
        void unregisterEarlyPlaneSource(const MWWorld::CellStore* cell, const osg::Node* node);

        void operator=(const Objects&);
        Objects(const Objects&);
    };
}
#endif
