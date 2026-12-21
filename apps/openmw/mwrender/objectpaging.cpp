// Modified by ItsThatNova, 2026-12-16. See FORK-NOTES.md.
#include "objectpaging.hpp"

#include <cmath>
#include <limits>
#include <typeinfo>
#include <unordered_map>
#include <vector>

#include <osg/Camera>
#include <osg/Geode>
#include <osg/Geometry>
#include <osg/LOD>
#include <osg/MatrixTransform>
#include <osg/Polytope>
#include <osg/Sequence>
#include <osg/Switch>
#include <osgAnimation/BasicAnimationManager>
#include <osgParticle/ParticleProcessor>
#include <osgParticle/ParticleSystemUpdater>
#include <osgUtil/CullVisitor>
#include <osgUtil/IncrementalCompileOperation>

#include <components/esm/path.hpp>
#include <components/esm3/esmreader.hpp>
#include <components/esm3/loadacti.hpp>
#include <components/esm3/loadcell.hpp>
#include <components/esm3/loadcont.hpp>
#include <components/esm3/loaddoor.hpp>
#include <components/esm3/loadstat.hpp>
#include <components/esm3/readerscache.hpp>
#include <components/esm4/loadacti.hpp>
#include <components/esm4/loadcont.hpp>
#include <components/esm4/loaddoor.hpp>
#include <components/esm4/loadfurn.hpp>
#include <components/esm4/loadstat.hpp>
#include <components/esm4/loadtree.hpp>
#include <components/misc/constants.hpp>
#include <components/misc/pathhelpers.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/misc/rng.hpp>
#include <components/nifosg/autotransform.hpp>
#include <components/resource/scenemanager.hpp>
#include <components/sceneutil/lightmanager.hpp>
#include <components/sceneutil/material.hpp>
#include <components/sceneutil/morphgeometry.hpp>
#include <components/sceneutil/nodecallback.hpp>
#include <components/sceneutil/occlusionculling.hpp>
#include <components/sceneutil/occlusionplanes.hpp>
#include <components/sceneutil/optimizer.hpp>
#include <components/sceneutil/positionattitudetransform.hpp>
#include <components/sceneutil/riggeometry.hpp>
#include <components/sceneutil/riggeometryosgaextension.hpp>
#include <components/sceneutil/templateref.hpp>
#include <components/sceneutil/userdata.hpp>
#include <components/sceneutil/util.hpp>
#include <components/sceneutil/vertexarrayobject.hpp>
#include <components/settings/values.hpp>
#include <components/terrain/viewdata.hpp>
#include <components/vfs/manager.hpp>

#include "apps/openmw/mwbase/environment.hpp"
#include "apps/openmw/mwbase/world.hpp"
#include "apps/openmw/mwclass/esm4base.hpp"
#include "apps/openmw/mwworld/esmstore.hpp"

#include "objects.hpp"
#include "occlusionculling.hpp"
#include "vismask.hpp"

namespace MWRender
{

    namespace
    {
        struct PagedPlaneSource
        {
            // Unmerged instances keep their transform node. Merged ones have none after optimization
            // and use mMerged instead.
            osg::ref_ptr<const SceneUtil::PositionAttitudeTransform> mInstance;
            osg::ref_ptr<const SceneUtil::OcclusionPlaneSet> mPlanes;
            MergedPlaneInstance mMerged;

            float radius() const { return mInstance ? mInstance->getBound().radius() : mMerged.mBound.radius(); }
            // Early-owner identity. Merged instances use the address of mMerged, which is what
            // EarlyPlaneCollector::addMerged records. Both are stable for the owning callback's life.
            const void* key() const
            {
                return mInstance ? static_cast<const void*>(static_cast<const osg::Node*>(mInstance.get()))
                                 : static_cast<const void*>(&mMerged);
            }
        };

        bool isBoundInCameraView(const osg::BoundingSphere& bound, const osgUtil::CullVisitor& cv);

        bool isInCameraView(const osg::Node& node, const osgUtil::CullVisitor& cv)
        {
            const osg::BoundingSphere& bound = node.getBound();
            if (!bound.valid())
                return false;
            if (!node.getCullingActive() || node.getNumChildrenWithCullingDisabled() != 0)
                return true;
            return isBoundInCameraView(bound, cv);
        }

        bool isBoundInCameraView(const osg::BoundingSphere& bound, const osgUtil::CullVisitor& cv)
        {
            if (!bound.valid())
                return false;
            // CullVisitor::isCulled modifies traversal mask results. Query without touching them.
            const osg::CullingSet& cullingSet = cv.getCurrentCullingSet();
            const auto cullingMask = cullingSet.getCullingMask();
            if ((cullingMask & osg::CullingSet::VIEW_FRUSTUM_CULLING) != 0)
            {
                const osg::Polytope& frustum = cullingSet.getFrustum();
                auto activePlanes = frustum.getCurrentMask();
                for (const osg::Plane& plane : frustum.getPlaneList())
                {
                    if (activePlanes == 0)
                        break;
                    if ((activePlanes & 1u) != 0 && plane.intersect(bound) < 0)
                        return false;
                    activePlanes >>= 1u;
                }
            }
            return (cullingMask & osg::CullingSet::SMALL_FEATURE_CULLING) == 0
                || (bound.center() * cullingSet.getPixelSizeVector()) * cullingSet.getSmallFeatureCullingPixelSize()
                <= bound.radius();
        }

        // Check the final drawable subtree after merging. Static record type and data variance alone
        // do not rule out model callbacks or nodes with bounds outside normal culling rules.
        class PagedChunkBoundsVisitor final : public osg::NodeVisitor
        {
        public:
            PagedChunkBoundsVisitor()
                : osg::NodeVisitor(TRAVERSE_ALL_CHILDREN)
            {
                setNodeMaskOverride(~0u);
            }

            void apply(osg::Node& node) override
            {
                if (!check(node) || (typeid(node) != typeid(osg::Group) && typeid(node) != typeid(osg::Geode)))
                    mEligible = false;
                if (mEligible)
                    traverse(node);
            }

            void apply(osg::Transform& node) override
            {
                if (!check(node) || node.getReferenceFrame() != osg::Transform::RELATIVE_RF
                    || (typeid(node) != typeid(osg::MatrixTransform)
                        && typeid(node) != typeid(SceneUtil::PositionAttitudeTransform)))
                    mEligible = false;
                if (!mEligible)
                    return;
                const auto previous = mLocalToChunk;
                if (!node.computeLocalToWorldMatrix(mLocalToChunk, this) || mLocalToChunk(0, 3) != 0.
                    || mLocalToChunk(1, 3) != 0. || mLocalToChunk(2, 3) != 0. || mLocalToChunk(3, 3) != 1.)
                    mEligible = false;
                if (mEligible)
                    traverse(node);
                mLocalToChunk = previous;
            }

            void apply(osg::Drawable& drawable) override
            {
                if (!check(drawable) || typeid(drawable) != typeid(osg::Geometry)
                    || (drawable.getDrawCallback() && !SceneUtil::hasVertexArrayObjectDrawCallback(drawable))
                    || drawable.getComputeBoundingBoxCallback() || !drawable.getBoundingBox().valid())
                    mEligible = false;
                if (!mEligible)
                    return;
                for (unsigned int i = 0; i < 8; ++i)
                {
                    const osg::Vec3d point = osg::Vec3d(drawable.getBoundingBox().corner(i)) * mLocalToChunk;
                    if (!std::isfinite(point.x()) || !std::isfinite(point.y()) || !std::isfinite(point.z()))
                    {
                        mEligible = false;
                        return;
                    }
                    mBounds.expandBy(point);
                }
            }

            osg::BoundingBoxd getBounds() const { return mEligible ? mBounds : osg::BoundingBoxd{}; }

        private:
            bool check(const osg::Node& node) const
            {
                return mEligible && node.isCullingActive() && node.getDataVariance() != osg::Object::DYNAMIC
                    && !node.getCullCallback() && !node.getUpdateCallback()
                    && node.getNumChildrenRequiringUpdateTraversal() == 0 && !node.getComputeBoundingSphereCallback();
            }

            bool mEligible = true;
            osg::Matrixd mLocalToChunk;
            osg::BoundingBoxd mBounds;
        };

        osg::BoundingBox translatePagedChunkBounds(const osg::BoundingBoxd& bound, const osg::Matrixd& chunkToWorld)
        {
            const osg::Vec3d translation = chunkToWorld.getTrans();
            if (chunkToWorld != osg::Matrixd::translate(translation))
                return {};

            constexpr float infinity = std::numeric_limits<float>::infinity();
            osg::Vec3f min, max;
            for (unsigned int i = 0; i < 3; ++i)
            {
                const double low = bound._min[i] + translation[i];
                const double high = bound._max[i] + translation[i];
                if (!(low > -std::numeric_limits<float>::max() && high < std::numeric_limits<float>::max()))
                    return {};
                // Preserve the enclosure when converting the bound to the MOC query type.
                min[i] = std::nextafter(static_cast<float>(low), -infinity);
                max[i] = std::nextafter(static_cast<float>(high), infinity);
                if (!std::isfinite(min[i]) || !std::isfinite(max[i]))
                    return {};
            }
            return osg::BoundingBox(min, max);
        }

        class PagedOcclusionCallback
            : public SceneUtil::NodeCallback<PagedOcclusionCallback, osg::Group*, osgUtil::CullVisitor*>
        {
        public:
            PagedOcclusionCallback(SceneUtil::OcclusionCuller* culler, std::vector<PagedPlaneSource> sources,
                bool testChunk, bool activeGrid, const osg::BoundingBoxd& chunkBounds)
                : mCuller(culler)
                , mSources(std::move(sources))
                , mTestChunk(testChunk)
                , mActiveGrid(activeGrid)
                , mChunkBounds(chunkBounds)
            {
            }

            void operator()(osg::Group* chunk, osgUtil::CullVisitor* cv)
            {
                constexpr auto paged = SceneUtil::PlaneOccluderSource::PagedStatic;
                // Shadow caster tests: OSG calls this after the chunk passed the shadow map's frustum
                // test. With shadow caster culling on, a chunk the ground rule hides is not visited in this map.
                SceneUtil::ShadowCasterVerdict shadowVerdict;
                if (mCuller->shadowPassActive() && mChunkBounds.valid())
                    shadowVerdict = mCuller->testShadowCaster(chunk,
                        translatePagedChunkBounds(mChunkBounds, osg::computeLocalToWorld(cv->getNodePath())), true);
                const osg::Camera* camera = cv->getCurrentCamera();
                const bool seedPlanes = !mSources.empty() && mCuller->canRasterizePlanes(paged);
                const bool testChunk = mTestChunk && mCuller->canTestPagedChunk(cv);
                bool visible = true;
                if (camera && camera->getName() == Constants::SceneCamera
                    && cv->getVisitorType() == osg::NodeVisitor::CULL_VISITOR && (seedPlanes || testChunk))
                {
                    auto* sample = testChunk ? mCuller->getPagedChunkSample(mActiveGrid) : nullptr;
                    const auto start = SceneUtil::startOcclusionTimer(sample != nullptr);
                    const osg::NodePath& path = cv->getNodePath();
                    const osg::Matrixd chunkToWorld = osg::computeLocalToWorld(path);
                    const osg::Node* earlyWrapper
                        = mCuller->isEarlyPlaneFrame(cv) && path.size() >= 2 && path.back() == chunk
                        ? path[path.size() - 2]
                        : nullptr;
                    // Skip only the aggregate whose own source actually seeded this prepared view.
                    if (testChunk && mChunkBounds.valid())
                    {
                        if (earlyWrapper && mCuller->isEarlyPlaneOwner(chunk, nullptr, earlyWrapper))
                            ++mCuller->getEarlyPlaneStats(paged).mOwnAggregateBypasses;
                        else
                        {
                            visible = mCuller->testVisiblePagedChunk(
                                translatePagedChunkBounds(mChunkBounds, chunkToWorld), sample);
                        }
                    }
                    if (sample)
                    {
                        ++sample->mVisited;
                        sample->mDecisionNanoseconds += SceneUtil::elapsedNanoseconds(start);
                    }
                    if (seedPlanes)
                    {
                        for (const auto& source : mSources)
                        {
                            if (!mCuller->canRasterizePlanes(paged))
                                break;
                            if (earlyWrapper && mCuller->isEarlyPlaneOwner(chunk, source.key(), earlyWrapper))
                            {
                                ++mCuller->getEarlyPlaneStats(paged).mDuplicateSkips;
                                continue;
                            }
                            if (!source.mInstance)
                            {
                                // Merged geometry is drawn whenever this chunk is, so only the view test applies.
                                if (!isBoundInCameraView(source.mMerged.mBound, *cv))
                                    continue;
                                mCuller->rasterizePlaneOccluders(
                                    *source.mPlanes, source.mMerged.mLocalToChunk * chunkToWorld, paged, false);
                                continue;
                            }
                            if (!cv->validNodeMask(*source.mInstance) || !isInCameraView(*source.mInstance, *cv))
                                continue;

                            osg::Matrixd localToWorld = chunkToWorld;
                            if (source.mInstance->computeLocalToWorldMatrix(localToWorld, cv))
                                mCuller->rasterizePlaneOccluders(*source.mPlanes, localToWorld, paged, false);
                        }
                    }
                }
                if (!visible || mCuller->skipShadowCaster(shadowVerdict))
                    return;
                if (shadowVerdict.skippable() && mCuller->shadowSampling())
                {
                    const auto start = SceneUtil::startOcclusionTimer(true);
                    traverse(chunk, cv);
                    mCuller->addShadowSkipTime(shadowVerdict, true, SceneUtil::elapsedNanoseconds(start));
                }
                else
                    traverse(chunk, cv);
            }

            void collectEarly(const osg::Node& wrapper, const osg::Group& chunk, const osg::Vec3f& offset,
                EarlyPlaneCollector& collector) const
            {
                if (!mActiveGrid || mSources.empty() || !collector.inView(chunk, offset))
                    return;
                for (const auto& source : mSources)
                {
                    if (!source.mInstance)
                    {
                        collector.addMerged(chunk, source.mMerged, *source.mPlanes, &wrapper, offset);
                        continue;
                    }
                    bool visibleChildren = source.mInstance->getNumChildren() != 0;
                    for (unsigned int i = 0; i < source.mInstance->getNumChildren() && visibleChildren; ++i)
                    {
                        const osg::Node& model = *source.mInstance->getChild(i);
                        const auto* callback = model.getCullCallback();
                        visibleChildren = collector.validMask(model)
                            && (!callback
                                || (dynamic_cast<const SceneUtil::LightListCallback*>(callback)
                                    && !callback->getNestedCallback()));
                    }
                    if (visibleChildren)
                        collector.add(chunk, *source.mInstance, *source.mPlanes, &wrapper, offset);
                }
            }

        private:
            osg::ref_ptr<SceneUtil::OcclusionCuller> mCuller;
            const std::vector<PagedPlaneSource> mSources;
            const bool mTestChunk;
            const bool mActiveGrid;
            const osg::BoundingBoxd mChunkBounds;
        };

        bool typeFilter(int type, bool far)
        {
            switch (type)
            {
                case ESM::REC_STAT:
                case ESM::REC_ACTI:
                case ESM::REC_DOOR:
                case ESM::REC_STAT4:
                case ESM::REC_DOOR4:
                case ESM::REC_TREE4:
                    return true;
                case ESM::REC_CONT:
                case ESM::REC_ACTI4:
                case ESM::REC_CONT4:
                case ESM::REC_FURN4:
                    return !far;

                default:
                    return false;
            }
        }

        template <typename Record>
        VFS::Path::Normalized getEsm4Model(const Record& record)
        {
            if (MWClass::ESM4Impl::isMarkerModel(record->mModel.getOriginal()))
                return {};
            return record->mModel.getNormalized();
        }

        VFS::Path::Normalized getModel(int type, ESM::RefId id, const MWWorld::ESMStore& store)
        {
            switch (type)
            {
                case ESM::REC_STAT:
                    return store.get<ESM::Static>().searchStatic(id)->mModel.getNormalized();
                case ESM::REC_ACTI:
                    return store.get<ESM::Activator>().searchStatic(id)->mModel.getNormalized();
                case ESM::REC_DOOR:
                    return store.get<ESM::Door>().searchStatic(id)->mModel.getNormalized();
                case ESM::REC_CONT:
                    return store.get<ESM::Container>().searchStatic(id)->mModel.getNormalized();
                case ESM::REC_STAT4:
                    return getEsm4Model(store.get<ESM4::Static>().searchStatic(id));
                case ESM::REC_DOOR4:
                    return getEsm4Model(store.get<ESM4::Door>().searchStatic(id));
                case ESM::REC_TREE4:
                    return getEsm4Model(store.get<ESM4::Tree>().searchStatic(id));
                case ESM::REC_ACTI4:
                    return getEsm4Model(store.get<ESM4::Activator>().searchStatic(id));
                case ESM::REC_CONT4:
                    return getEsm4Model(store.get<ESM4::Container>().searchStatic(id));
                case ESM::REC_FURN4:
                    return getEsm4Model(store.get<ESM4::Furniture>().searchStatic(id));
                default:
                    return {};
            }
        }
    }

    void ObjectPaging::seedEarlyOccluders(SceneUtil::OcclusionCuller& culler, osgUtil::CullVisitor& cv,
        const Terrain::ViewData& view, EarlyPlaneCollector& collector)
    {
        constexpr auto paged = SceneUtil::PlaneOccluderSource::PagedStatic;
        const osg::Camera* camera = cv.getCurrentCamera();
        if (!camera || camera->getName() != Constants::SceneCamera || !culler.isEarlyPlaneFrame(&cv)
            || !culler.canRasterizeEarlyPlanes(paged) || (cv.getTraversalMask() & Mask_Static) == 0
            || !osg::computeLocalToWorld(cv.getNodePath()).isIdentity())
            return;
        if (view.getNumEntries() == 0)
            return;
        for (unsigned int i = 0; i < view.getNumEntries(); ++i)
            if (!view.getEntry(i).mRenderingNode)
                return;

        culler.recordReadyEarlyPageView();
        const bool timing = culler.isTimingEnabled();
        const auto start = SceneUtil::startOcclusionTimer(timing);
        collector.begin(cv);
        for (unsigned int i = 0; i < view.getNumEntries(); ++i)
        {
            const auto* wrapper
                = dynamic_cast<const SceneUtil::PositionAttitudeTransform*>(view.getEntry(i).mRenderingNode.get());
            if (!wrapper || wrapper->getReferenceFrame() != osg::Transform::RELATIVE_RF || wrapper->getCullCallback()
                || wrapper->getAttitude() != osg::Quat() || wrapper->getScale() != osg::Vec3f(1, 1, 1)
                || !collector.inView(*wrapper))
                continue;
            const osg::Vec3f offset = wrapper->getPosition();
            for (unsigned int childIndex = 0; childIndex < wrapper->getNumChildren(); ++childIndex)
            {
                const auto* chunk = wrapper->getChild(childIndex)->asGroup();
                if (!chunk || (chunk->getNodeMask() & Mask_Static) == 0)
                    continue;
                for (const osg::Callback* callback = chunk->getCullCallback(); callback;
                    callback = callback->getNestedCallback())
                {
                    if (const auto* occlusion = dynamic_cast<const PagedOcclusionCallback*>(callback))
                    {
                        occlusion->collectEarly(*wrapper, *chunk, offset, collector);
                        break;
                    }
                    if (!dynamic_cast<const SceneUtil::LightListCallback*>(callback))
                        break;
                }
            }
        }
        if (timing)
            culler.getEarlyPlaneStats(paged).mSelectionNanoseconds += SceneUtil::elapsedNanoseconds(start);
        collector.seed(culler, paged);
    }

    osg::ref_ptr<osg::Node> ObjectPaging::getChunk(float size, const osg::Vec2f& center, unsigned char /*lod*/,
        unsigned int lodFlags, bool activeGrid, const osg::Vec3f& viewPoint, bool compile)
    {
        if (activeGrid && !mActiveGrid)
            return nullptr;

        const ChunkId id = std::make_tuple(center, size, activeGrid);

        if (const osg::ref_ptr<osg::Object> obj = mCache->getRefFromObjectCache(id))
            return static_cast<osg::Node*>(obj.get());

        const unsigned char lod = static_cast<unsigned char>(lodFlags >> (4 * 4));
        osg::ref_ptr<osg::Node> node = createChunk(size, center, activeGrid, viewPoint, compile, lod);
        mCache->addEntryToObjectCache(id, node.get());
        return node;
    }

    namespace
    {
        class CanOptimizeCallback : public SceneUtil::Optimizer::IsOperationPermissibleForObjectCallback
        {
        public:
            bool isOperationPermissibleForObjectImplementation(
                const SceneUtil::Optimizer* optimizer, const osg::Drawable* node, unsigned int option) const override
            {
                return true;
            }
            bool isOperationPermissibleForObjectImplementation(
                const SceneUtil::Optimizer* optimizer, const osg::Node* node, unsigned int option) const override
            {
                return (node->getDataVariance() != osg::Object::DYNAMIC);
            }
        };

        using LODRange = osg::LOD::MinMaxPair;

        LODRange intersection(const LODRange& left, const LODRange& right)
        {
            return { std::max(left.first, right.first), std::min(left.second, right.second) };
        }

        bool empty(const LODRange& r)
        {
            return r.first >= r.second;
        }

        LODRange operator/(const LODRange& r, float div)
        {
            return { r.first / div, r.second / div };
        }

        class CopyOp : public osg::CopyOp
        {
        public:
            bool mActiveGrid = false;
            LODRange mDistances = { 0.f, 0.f };
            osg::Node::NodeMask mCopyMask = ~0u;

            CopyOp(bool activeGrid, osg::Node::NodeMask copyMask)
                : mActiveGrid(activeGrid)
                , mCopyMask(copyMask)
            {
            }

            void copy(const osg::Node* toCopy, osg::Group* attachTo)
            {
                const osg::Group* groupToCopy = toCopy->asGroup();
                if (toCopy->getStateSet() || toCopy->asTransform() || !groupToCopy)
                    attachTo->addChild(operator()(toCopy));
                else
                {
                    for (unsigned int i = 0; i < groupToCopy->getNumChildren(); ++i)
                        attachTo->addChild(operator()(groupToCopy->getChild(i)));
                }
            }

            osg::Node* operator()(const osg::Node* node) const override
            {
                if (!(node->getNodeMask() & mCopyMask))
                    return nullptr;

                if (const osg::Drawable* d = node->asDrawable())
                    return operator()(d);

                if (dynamic_cast<const osgParticle::ParticleProcessor*>(node))
                    return nullptr;
                if (dynamic_cast<const osgParticle::ParticleSystemUpdater*>(node))
                    return nullptr;

                if (const osg::Switch* sw = node->asSwitch())
                {
                    osg::Group* n = new osg::Group;
                    for (unsigned int i = 0; i < sw->getNumChildren(); ++i)
                        if (sw->getValue(i))
                            n->addChild(operator()(sw->getChild(i)));
                    n->setDataVariance(osg::Object::STATIC);
                    return n;
                }
                if (const osg::LOD* lod = dynamic_cast<const osg::LOD*>(node))
                {
                    std::vector<std::pair<osg::ref_ptr<osg::Node>, LODRange>> children;
                    for (unsigned int i = 0; i < lod->getNumChildren(); ++i)
                        if (const auto r = intersection(lod->getRangeList()[i], mDistances); !empty(r))
                            children.emplace_back(operator()(lod->getChild(i)), lod->getRangeList()[i]);
                    if (children.empty())
                        return nullptr;

                    if (children.size() == 1)
                        return children.front().first.release();
                    else
                    {
                        osg::LOD* n = new osg::LOD;
                        for (const auto& [child, range] : children)
                            n->addChild(child, range.first, range.second);
                        n->setRangeMode(lod->getRangeMode());
                        n->setCenterMode(lod->getCenterMode());
                        n->setCenter(lod->getCenter());
                        n->setRadius(lod->getRadius());
                        n->setDataVariance(osg::Object::STATIC);
                        return n;
                    }
                }
                if (const osg::Sequence* sq = dynamic_cast<const osg::Sequence*>(node))
                {
                    osg::Group* n = new osg::Group;
                    n->addChild(operator()(sq->getChild(sq->getValue() != -1 ? sq->getValue() : 0)));
                    n->setDataVariance(osg::Object::STATIC);
                    return n;
                }

                if (!mActiveGrid)
                {
                    if (const auto* autoTransform = dynamic_cast<const NifOsg::AutoTransform*>(node))
                    {
                        osg::MatrixTransform* n = new osg::MatrixTransform();
                        n->setMatrix(autoTransform->computeMatrix(nullptr));

                        for (unsigned int i = 0; i < autoTransform->getNumChildren(); ++i)
                            if (osg::Node* clonedChild = operator()(autoTransform->getChild(i)))
                                n->addChild(clonedChild);

                        n->setDataVariance(osg::Object::STATIC);

                        handleCallbacks(node, n);

                        return n;
                    }
                }

                osg::Node* cloned = static_cast<osg::Node*>(node->clone(*this));
                if (!mActiveGrid)
                    cloned->setDataVariance(osg::Object::STATIC);
                cloned->setUserDataContainer(nullptr);
                cloned->setName("");

                handleCallbacks(node, cloned);

                return cloned;
            }

            void handleCallbacks(const osg::Node* node, osg::Node* cloned) const
            {
                for (const osg::Callback* callback = node->getCullCallback(); callback != nullptr;
                     callback = callback->getNestedCallback())
                {
                    if (node->getCullCallback()->getNestedCallback())
                    {
                        osg::Callback* clonedCallback = osg::clone(callback, osg::CopyOp::SHALLOW_COPY);
                        clonedCallback->setNestedCallback(nullptr);
                        cloned->addCullCallback(clonedCallback);
                    }
                    else
                        cloned->addCullCallback(const_cast<osg::Callback*>(callback));
                }
            }
            osg::Drawable* operator()(const osg::Drawable* drawable) const override
            {
                if (!(drawable->getNodeMask() & mCopyMask))
                    return nullptr;

                if (dynamic_cast<const osgParticle::ParticleSystem*>(drawable))
                    return nullptr;

                if (dynamic_cast<const SceneUtil::OsgaRigGeometry*>(drawable))
                    return nullptr;
                if (const SceneUtil::RigGeometry* rig = dynamic_cast<const SceneUtil::RigGeometry*>(drawable))
                    return operator()(rig->getSourceGeometry());
                if (const SceneUtil::MorphGeometry* morph = dynamic_cast<const SceneUtil::MorphGeometry*>(drawable))
                    return operator()(morph->getSourceGeometry());

                if (getCopyFlags() & DEEP_COPY_DRAWABLES)
                {
                    osg::Drawable* d = static_cast<osg::Drawable*>(drawable->clone(*this));
                    d->setDataVariance(osg::Object::STATIC);
                    d->setUserDataContainer(nullptr);
                    d->setName("");
                    return d;
                }
                else
                    return const_cast<osg::Drawable*>(drawable);
            }
            osg::Callback* operator()(const osg::Callback* callback) const override { return nullptr; }
        };

        class AnalyzeVisitor : public osg::NodeVisitor
        {
        public:
            AnalyzeVisitor(osg::Node::NodeMask analyzeMask)
                : osg::NodeVisitor(TRAVERSE_ALL_CHILDREN)
                , mCurrentStateSet(nullptr)
            {
                setTraversalMask(analyzeMask);
            }

            typedef std::unordered_map<osg::StateSet*, unsigned int> StateSetCounter;
            struct Result
            {
                StateSetCounter mStateSetCounter;
                unsigned int mNumVerts = 0;
            };

            void apply(osg::Node& node) override
            {
                if (node.getStateSet())
                    mCurrentStateSet = node.getStateSet();

                if (osg::Switch* sw = node.asSwitch())
                {
                    for (unsigned int i = 0; i < sw->getNumChildren(); ++i)
                        if (sw->getValue(i))
                            traverse(*sw->getChild(i));
                    return;
                }
                if (osg::LOD* lod = dynamic_cast<osg::LOD*>(&node))
                {
                    for (unsigned int i = 0; i < lod->getNumChildren(); ++i)
                        if (const auto r = intersection(lod->getRangeList()[i], mDistances); !empty(r))
                            traverse(*lod->getChild(i));
                    return;
                }
                if (osg::Sequence* sq = dynamic_cast<osg::Sequence*>(&node))
                {
                    traverse(*sq->getChild(sq->getValue() != -1 ? sq->getValue() : 0));
                    return;
                }

                traverse(node);
            }
            void apply(osg::Geometry& geom) override
            {
                if (osg::Array* array = geom.getVertexArray())
                    mResult.mNumVerts += array->getNumElements();

                ++mResult.mStateSetCounter[mCurrentStateSet];
                ++mGlobalStateSetCounter[mCurrentStateSet];
            }
            Result retrieveResult()
            {
                Result result = mResult;
                mResult = Result();
                mCurrentStateSet = nullptr;
                return result;
            }
            void addInstance(const Result& result)
            {
                for (auto pair : result.mStateSetCounter)
                    mGlobalStateSetCounter[pair.first] += pair.second;
            }
            float getMergeBenefit(const Result& result)
            {
                if (result.mStateSetCounter.empty())
                    return 1;
                float mergeBenefit = 0;
                for (auto pair : result.mStateSetCounter)
                {
                    mergeBenefit += mGlobalStateSetCounter[pair.first];
                }
                mergeBenefit /= result.mStateSetCounter.size();
                return mergeBenefit;
            }

            Result mResult;
            osg::StateSet* mCurrentStateSet;
            StateSetCounter mGlobalStateSetCounter;
            LODRange mDistances = { 0.f, 0.f };
        };

        class DebugVisitor : public osg::NodeVisitor
        {
        public:
            DebugVisitor()
                : osg::NodeVisitor(TRAVERSE_ALL_CHILDREN)
            {
            }
            void apply(osg::Drawable& node) override
            {
                osg::ref_ptr<SceneUtil::Material> m(new SceneUtil::Material);
                osg::Vec4f color(
                    Misc::Rng::rollProbability(), Misc::Rng::rollProbability(), Misc::Rng::rollProbability(), 0.f);
                color.normalize();
                m->setDiffuse(osg::Vec4f(0.1f, 0.1f, 0.1f, 1.f));
                m->setAmbient(osg::Vec4f(0.1f, 0.1f, 0.1f, 1.f));
                m->setEmission(osg::Vec4f(color));
                m->setVertexColorMode(SceneUtil::VertexColorModes::None);
                osg::ref_ptr<osg::StateSet> stateset = node.getStateSet()
                    ? osg::clone(node.getStateSet(), osg::CopyOp::SHALLOW_COPY)
                    : new osg::StateSet;
                stateset->setAttribute(m);
                m->updateStateSet(stateset);
                node.setStateSet(stateset);
            }
        };

        class AddRefnumMarkerVisitor : public osg::NodeVisitor
        {
        public:
            AddRefnumMarkerVisitor(ESM::RefNum refnum)
                : osg::NodeVisitor(TRAVERSE_ALL_CHILDREN)
                , mRefnum(refnum)
            {
            }
            ESM::RefNum mRefnum;
            void apply(osg::Geometry& node) override
            {
                RefnumMarker marker;
                marker.mRefnum = mRefnum;
                if (osg::Array* array = node.getVertexArray())
                    marker.mNumVertices = array->getNumElements();
                SceneUtil::addUserData(node, marker);
            }
        };
    }

    ObjectPaging::ObjectPaging(Resource::SceneManager* sceneManager, ESM::RefId worldspace)
        : Resource::NodeResourceManager<ChunkId>(nullptr, Settings::cells().mCacheExpiryDelay)
        , Terrain::QuadTreeWorld::ChunkManager(worldspace)
        , mSceneManager(sceneManager)
        , mActiveGrid(Settings::terrain().mObjectPagingActiveGrid)
        , mDebugBatches(Settings::terrain().mDebugChunks)
        , mMergeFactor(Settings::terrain().mObjectPagingMergeFactor)
        , mMinSize(Settings::terrain().mObjectPagingMinSize)
        , mMinSizeMergeFactor(Settings::terrain().mObjectPagingMinSizeMergeFactor)
        , mMinSizeCostMultiplier(Settings::terrain().mObjectPagingMinSizeCostMultiplier)
        , mRefTrackerLocked(false)
    {
    }

    void ObjectPaging::setOcclusionPlaneObjects(const Objects& objects)
    {
        mOcclusionPlaneObjects = &objects;
    }

    namespace
    {
        struct PagedCellRef
        {
            ESM::RefId mRefId;
            ESM::RefNum mRefNum;
            osg::Vec3f mPosition;
            osg::Vec3f mRotation;
            float mScale;
        };

        PagedCellRef makePagedCellRef(const ESM::CellRef& value)
        {
            return PagedCellRef{
                .mRefId = value.mRefID,
                .mRefNum = value.mRefNum,
                .mPosition = value.mPos.asVec3(),
                .mRotation = value.mPos.asRotationVec3(),
                .mScale = value.mScale,
            };
        }

        PagedCellRef makePagedCellRef(const ESM4::Reference& value)
        {
            return PagedCellRef{
                .mRefId = value.mBaseObj,
                .mRefNum = value.mId,
                .mPosition = value.mPos.asVec3(),
                .mRotation = value.mPos.asRotationVec3(),
                .mScale = value.mScale,
            };
        }

        std::map<ESM::RefNum, PagedCellRef> collectESM3References(
            float size, const osg::Vec2i& startCell, const MWWorld::ESMStore& store)
        {
            std::map<ESM::RefNum, PagedCellRef> refs;
            ESM::ReadersCache readers;
            for (int cellX = startCell.x(); cellX < startCell.x() + size; ++cellX)
            {
                for (int cellY = startCell.y(); cellY < startCell.y() + size; ++cellY)
                {
                    const ESM::Cell* cell = store.get<ESM::Cell>().searchStatic(cellX, cellY);
                    if (!cell)
                        continue;
                    for (size_t i = 0; i < cell->mContextList.size(); ++i)
                    {
                        try
                        {
                            const std::size_t index = static_cast<std::size_t>(cell->mContextList[i].index);
                            const ESM::ReadersCache::BusyItem reader = readers.get(index);
                            cell->restore(*reader, i);
                            ESM::CellRef ref;
                            ESM::MovedCellRef cMRef;
                            bool deleted = false;
                            bool moved = false;
                            while (ESM::Cell::getNextRef(
                                *reader, ref, deleted, cMRef, moved, ESM::Cell::GetNextRefMode::LoadOnlyNotMoved))
                            {
                                if (moved)
                                    continue;

                                if (std::find(cell->mMovedRefs.begin(), cell->mMovedRefs.end(), ref.mRefNum)
                                    != cell->mMovedRefs.end())
                                    continue;

                                int type = store.findStatic(ref.mRefID);
                                if (!typeFilter(type, size >= 2))
                                    continue;
                                if (deleted)
                                {
                                    refs.erase(ref.mRefNum);
                                    continue;
                                }
                                refs.insert_or_assign(ref.mRefNum, makePagedCellRef(ref));
                            }
                        }
                        catch (const std::exception& e)
                        {
                            Log(Debug::Warning) << "Failed to collect references from cell \"" << cell->getDescription()
                                                << "\": " << e.what();
                            continue;
                        }
                    }
                    for (const auto& [ref, deleted] : cell->mLeasedRefs)
                    {
                        if (deleted)
                        {
                            refs.erase(ref.mRefNum);
                            continue;
                        }
                        int type = store.findStatic(ref.mRefID);
                        if (!typeFilter(type, size >= 2))
                            continue;
                        refs.insert_or_assign(ref.mRefNum, makePagedCellRef(ref));
                    }
                }
            }
            return refs;
        }

        std::map<ESM::RefNum, PagedCellRef> collectESM4References(
            float size, const osg::Vec2i& startCell, ESM::RefId worldspace)
        {
            std::map<ESM::RefNum, PagedCellRef> refs;
            const auto& store = MWBase::Environment::get().getWorld()->getStore();
            for (int cellX = startCell.x(); cellX < startCell.x() + size; ++cellX)
            {
                for (int cellY = startCell.y(); cellY < startCell.y() + size; ++cellY)
                {
                    const ESM4::Cell* cell
                        = store.get<ESM4::Cell>().searchExterior(ESM::ExteriorCellLocation(cellX, cellY, worldspace));
                    if (!cell)
                        continue;
                    for (const ESM4::Reference* ref4 : store.get<ESM4::Reference>().getByCell(cell->mId))
                    {
                        if (ref4->mFlags & ESM4::Rec_Disabled)
                            continue;
                        int type = store.findStatic(ref4->mBaseObj);
                        if (!typeFilter(type, size >= 2))
                            continue;
                        if (!ref4->mEsp.parent.isZeroOrUnset())
                        {
                            const ESM4::Reference* parentRef
                                = store.get<ESM4::Reference>().searchStatic(ref4->mEsp.parent);
                            if (parentRef)
                            {
                                bool parentDisabled = parentRef->mFlags & ESM4::Rec_Disabled;
                                bool inversed = ref4->mEsp.flags & ESM4::EnableParent::Flag_Inversed;
                                if (parentDisabled != inversed)
                                    continue;
                            }
                        }
                        refs.insert_or_assign(ref4->mId, makePagedCellRef(*ref4));
                    }
                }
            }
            return refs;
        }
    }

    osg::ref_ptr<osg::Node> ObjectPaging::createChunk(float size, const osg::Vec2f& center, bool activeGrid,
        const osg::Vec3f& viewPoint, bool compile, unsigned char lod)
    {
        const osg::Vec2i startCell(static_cast<int>(std::floor(center.x() - size / 2.f)),
            static_cast<int>(std::floor(center.y() - size / 2.f)));
        const MWBase::World& world = *MWBase::Environment::get().getWorld();
        const MWWorld::ESMStore& store = world.getStore();

        std::map<ESM::RefNum, PagedCellRef> refs;

        if (mWorldspace == ESM::Cell::sDefaultWorldspaceId)
        {
            refs = collectESM3References(size, startCell, store);
        }
        else
        {
            refs = collectESM4References(size, startCell, mWorldspace);
        }

        if (activeGrid && !refs.empty())
        {
            std::lock_guard<std::mutex> lock(mRefTrackerMutex);
            const std::set<ESM::RefNum>& blacklist = getRefTracker().mBlacklist;
            if (blacklist.size() < refs.size())
            {
                for (ESM::RefNum ref : blacklist)
                    refs.erase(ref);
            }
            else
            {
                std::erase_if(refs, [&](const auto& ref) { return blacklist.contains(ref.first); });
            }
        }

        const osg::Vec2f minBound = (center - osg::Vec2f(size / 2.f, size / 2.f));
        const osg::Vec2f maxBound = (center + osg::Vec2f(size / 2.f, size / 2.f));
        const osg::Vec2i floorMinBound(
            static_cast<int>(std::floor(minBound.x())), static_cast<int>(std::floor(minBound.y())));
        const osg::Vec2i ceilMaxBound(
            static_cast<int>(std::ceil(maxBound.x())), static_cast<int>(std::ceil(maxBound.y())));
        struct Instance
        {
            const PagedCellRef* mRef;
            osg::ref_ptr<const SceneUtil::OcclusionPlaneSet> mPlanes;
            bool mChunkStatic;
        };
        struct InstanceList
        {
            std::vector<Instance> mInstances;
            AnalyzeVisitor::Result mAnalyzeResult;
            bool mNeedCompile = false;
        };
        typedef std::map<osg::ref_ptr<const osg::Node>, InstanceList> NodeMap;
        NodeMap nodes;
        std::vector<ESM::RefNum> refnums;

        // Mask_UpdateVisitor is used in such cases in NIF loader:
        // 1. For collision nodes, which is not supposed to be rendered.
        // 2. For nodes masked via Flag_Hidden (VisController can change this flag value at runtime).
        // Since ObjectPaging does not handle VisController, we can just ignore both types of nodes.
        constexpr auto copyMask = ~Mask_UpdateVisitor;

        const int cellSize = getCellSize(mWorldspace);
        const float smallestDistanceToChunk = (size > 1 / 8.f) ? (size * cellSize) : 0.f;
        const float higherDistanceToChunk
            = activeGrid ? ((size < 1) ? 5 : 3) * cellSize * size + 1 : smallestDistanceToChunk + 1;
        const LODRange lodDistances = activeGrid ? LODRange{ 0.f, std::numeric_limits<float>::max() }
                                                 : LODRange{ smallestDistanceToChunk, higherDistanceToChunk };

        AnalyzeVisitor analyzeVisitor(copyMask);
        const float minSize = mMinSizeMergeFactor ? mMinSize * mMinSizeMergeFactor : mMinSize;
        const bool testPagedChunks = mOcclusionCuller && mOcclusionCuller->pagedChunkTestsEnabled()
            && mWorldspace == ESM::Cell::sDefaultWorldspaceId;
        for (const auto& [refNum, ref] : refs)
        {
            if (size < 1.f)
            {
                const osg::Vec3f cellPos = ref.mPosition / static_cast<float>(cellSize);
                if ((minBound.x() > floorMinBound.x() && cellPos.x() < minBound.x())
                    || (minBound.y() > floorMinBound.y() && cellPos.y() < minBound.y())
                    || (maxBound.x() < ceilMaxBound.x() && cellPos.x() >= maxBound.x())
                    || (maxBound.y() < ceilMaxBound.y() && cellPos.y() >= maxBound.y()))
                    continue;
            }

            const float dSqr = (viewPoint - ref.mPosition).length2();
            if (!activeGrid)
            {
                std::lock_guard<std::mutex> lock(mSizeCacheMutex);
                SizeCache::iterator found = mSizeCache.find(refNum);
                if (found != mSizeCache.end() && found->second < dSqr * minSize * minSize)
                    continue;
            }

            if (Misc::ResourceHelpers::isHiddenMarker(ref.mRefId))
                continue;

            const int type = store.findStatic(ref.mRefId);
            VFS::Path::Normalized model = getModel(type, ref.mRefId, store);
            if (model.empty())
                continue;
            model = Misc::ResourceHelpers::correctMeshPath(model);

            if (activeGrid && type != ESM::REC_STAT && type != ESM::REC_STAT4)
            {
                model = Misc::ResourceHelpers::correctActorModelPath(model, mSceneManager->getVFS());
                constexpr VFS::Path::ExtensionView nif("nif");
                if (model.extension() == nif)
                {
                    VFS::Path::Normalized kfname = model;
                    constexpr VFS::Path::ExtensionView kf("kf");
                    kfname.changeExtension(kf);
                    if (mSceneManager->getVFS()->exists(kfname))
                        continue;
                }
            }

            if (!activeGrid)
            {
                std::lock_guard<std::mutex> lock(mLODNameCacheMutex);
                LODNameCacheKey key{ model, lod };
                LODNameCache::const_iterator found = mLODNameCache.lower_bound(key);
                if (found != mLODNameCache.end() && found->first == key)
                    model = found->second;
                else
                    model = mLODNameCache
                                .emplace_hint(found, std::move(key),
                                    Misc::ResourceHelpers::getLODMeshName(world.getESMVersions()[refNum.mContentFile],
                                        model, *mSceneManager->getVFS(), lod))
                                ->second;
            }

            osg::ref_ptr<const osg::Node> cnode = mSceneManager->getTemplate(model, false);

            if (activeGrid)
            {
                if (cnode->getNumChildrenRequiringUpdateTraversal() > 0
                    || SceneUtil::hasUserDescription(cnode, Constants::NightDayLabel)
                    || SceneUtil::hasUserDescription(cnode, Constants::HerbalismLabel)
                    || (cnode->getName() == "Collada visual scene group"
                        && dynamic_cast<const osgAnimation::BasicAnimationManager*>(cnode->getUpdateCallback())))
                    continue;
                else
                    refnums.push_back(refNum);
            }

            {
                std::lock_guard<std::mutex> lock(mRefTrackerMutex);
                if (getRefTracker().mDisabled.count(refNum))
                    continue;
            }

            const float radius2 = cnode->getBound().radius2() * ref.mScale * ref.mScale;
            if (radius2 < dSqr * minSize * minSize && !activeGrid)
            {
                std::lock_guard<std::mutex> lock(mSizeCacheMutex);
                mSizeCache[refNum] = radius2;
                continue;
            }

            osg::ref_ptr<const SceneUtil::OcclusionPlaneSet> planes;
            const bool chunkStatic = testPagedChunks && type == ESM::REC_STAT && std::isfinite(ref.mScale)
                && ref.mScale > 0.f && !cnode->getUpdateCallback() && !cnode->getNumChildrenRequiringUpdateTraversal()
                && !SceneUtil::hasUserDescription(cnode, Constants::NightDayLabel)
                && !SceneUtil::hasUserDescription(cnode, Constants::HerbalismLabel);
            if (mOcclusionPlaneObjects && activeGrid && mWorldspace == ESM::Cell::sDefaultWorldspaceId
                && type == ESM::REC_STAT && std::isfinite(ref.mScale) && ref.mScale > 0.f)
            {
                planes = mOcclusionPlaneObjects->findOcclusionPlanes(model, *cnode);
            }
            const auto emplaced = nodes.emplace(std::move(cnode), InstanceList());
            if (emplaced.second)
            {
                analyzeVisitor.mDistances = lodDistances / ref.mScale;
                const osg::Node* const nodePtr = emplaced.first->first.get();
                // const-trickery required because there is no const version of NodeVisitor
                const_cast<osg::Node*>(nodePtr)->accept(analyzeVisitor);
                emplaced.first->second.mAnalyzeResult = analyzeVisitor.retrieveResult();
                emplaced.first->second.mNeedCompile = compile && nodePtr->referenceCount() <= 2;
            }
            else
                analyzeVisitor.addInstance(emplaced.first->second.mAnalyzeResult);
            emplaced.first->second.mInstances.push_back({ &ref, std::move(planes), chunkStatic });
        }

        const osg::Vec3f worldCenter
            = osg::Vec3f(center.x(), center.y(), 0) * static_cast<float>(getCellSize(mWorldspace));
        osg::ref_ptr<osg::Group> group = new osg::Group;
        osg::ref_ptr<osg::Group> mergeGroup = new osg::Group;
        std::vector<osg::ref_ptr<const osg::Node>> templateRefs;
        osgUtil::StateToCompile stateToCompile(0, nullptr);
        CopyOp copyop(activeGrid, copyMask);
        std::vector<PagedPlaneSource> planeSources;
        bool allInputsStatic = testPagedChunks;
        for (const auto& pair : nodes)
        {
            const osg::Node* cnode = pair.first;

            const AnalyzeVisitor::Result& analyzeResult = pair.second.mAnalyzeResult;

            const float mergeCost = analyzeResult.mNumVerts * size;
            const float mergeBenefit = analyzeVisitor.getMergeBenefit(analyzeResult) * mMergeFactor;
            const bool merge = mergeBenefit > mergeCost;

            const float factor2
                = mergeBenefit > 0 ? std::min(1.f, mergeCost * mMinSizeCostMultiplier / mergeBenefit) : 1;
            const float minSizeMergeFactor2 = (1 - factor2) * mMinSizeMergeFactor + factor2;
            const float minSizeMerged = minSizeMergeFactor2 > 0 ? mMinSize * minSizeMergeFactor2 : mMinSize;

            unsigned int numinstances = 0;
            for (const auto& instance : pair.second.mInstances)
            {
                const PagedCellRef& ref = *instance.mRef;

                if (!activeGrid && minSizeMerged != minSize
                    && cnode->getBound().radius2() * ref.mScale * ref.mScale
                        < (viewPoint - ref.mPosition).length2() * minSizeMerged * minSizeMerged)
                    continue;

                const osg::Vec3f nodePos = ref.mPosition - worldCenter;
                const osg::Quat nodeAttitude = osg::Quat(ref.mRotation.z(), osg::Vec3f(0, 0, -1))
                    * osg::Quat(ref.mRotation.y(), osg::Vec3f(0, -1, 0))
                    * osg::Quat(ref.mRotation.x(), osg::Vec3f(-1, 0, 0));
                const osg::Vec3f nodeScale(ref.mScale, ref.mScale, ref.mScale);

                osg::ref_ptr<osg::Group> trans;
                if (merge)
                {
                    // Optimizer currently supports only MatrixTransforms.
                    osg::Matrixf matrix;
                    matrix.preMultTranslate(nodePos);
                    matrix.preMultRotate(nodeAttitude);
                    matrix.preMultScale(nodeScale);
                    trans = new osg::MatrixTransform(matrix);
                    trans->setDataVariance(osg::Object::STATIC);
                }
                else
                {
                    trans = new SceneUtil::PositionAttitudeTransform;
                    SceneUtil::PositionAttitudeTransform* pat
                        = static_cast<SceneUtil::PositionAttitudeTransform*>(trans.get());
                    pat->setPosition(nodePos);
                    pat->setScale(nodeScale);
                    pat->setAttitude(nodeAttitude);
                }

                // DO NOT COPY AND PASTE THIS CODE. Cloning osg::Geometry without also cloning its contained Arrays is
                // generally unsafe. In this specific case the operation is safe under the following two assumptions:
                // - When Arrays are removed or replaced in the cloned geometry, the original Arrays in their place must
                // outlive the cloned geometry regardless. (ensured by the templateRefs vector below)
                // - Arrays that we add or replace in the cloned geometry must be explicitely forbidden from reusing
                // BufferObjects of the original geometry. (ensured by needvbo() in optimizer.cpp)
                copyop.setCopyFlags(merge ? osg::CopyOp::DEEP_COPY_NODES | osg::CopyOp::DEEP_COPY_DRAWABLES
                                          : osg::CopyOp::DEEP_COPY_NODES);
                copyop.mDistances = lodDistances / ref.mScale;
                copyop.copy(cnode, trans);

                if (activeGrid)
                {
                    if (merge)
                    {
                        AddRefnumMarkerVisitor visitor(ref.mRefNum);
                        trans->accept(visitor);
                    }
                    else
                    {
                        RefnumMarker marker;
                        marker.mRefnum = ref.mRefNum;
                        SceneUtil::addUserData(*trans, marker);
                    }
                }

                osg::Group* const attachTo = merge ? mergeGroup : group;
                const bool attached = attachTo->addChild(trans);
                if (allInputsStatic && attached && !instance.mChunkStatic)
                    allInputsStatic = false;
                // Unmerged copies retain the actual transform and visible subtree on this chunk.
                if (attached && !merge && instance.mPlanes && trans->getNumChildren() != 0 && trans->getBound().valid()
                    && std::isfinite(trans->getBound().radius()))
                    planeSources.push_back({ static_cast<const SceneUtil::PositionAttitudeTransform*>(trans.get()),
                        instance.mPlanes, {} });
                // Merged copies lose their transform to the optimizer below. Keep the same transform and
                // the copied subtree's bound now; the merged geometry is drawn whenever the chunk is.
                // Plane sets exist only for active-grid statics without LOD, switch or billboard nodes,
                // so the copy is the full model the planes were extracted from.
                if (attached && merge && instance.mPlanes && trans->getNumChildren() != 0 && trans->getBound().valid()
                    && std::isfinite(trans->getBound().radius()))
                {
                    MergedPlaneInstance merged;
                    merged.mLocalToChunk.makeIdentity();
                    merged.mLocalToChunk.preMultTranslate(osg::Vec3d(nodePos));
                    merged.mLocalToChunk.preMultRotate(osg::Quat(nodeAttitude));
                    merged.mLocalToChunk.preMultScale(osg::Vec3d(nodeScale));
                    merged.mBound = trans->getBound();
                    merged.mAttitude = nodeAttitude;
                    merged.mScale = ref.mScale;
                    planeSources.push_back({ nullptr, instance.mPlanes, merged });
                }
                ++numinstances;
            }
            if (numinstances > 0)
            {
                // add a ref to the original template to help verify the safety of shallow cloning operations
                // in addition, we hint to the cache that it's still being used and should be kept in cache
                templateRefs.emplace_back(cnode);

                if (pair.second.mNeedCompile)
                {
                    int mode = osgUtil::GLObjectsVisitor::COMPILE_STATE_ATTRIBUTES;
                    if (!merge)
                        mode |= osgUtil::GLObjectsVisitor::COMPILE_DISPLAY_LISTS;
                    stateToCompile._mode = mode;
                    const_cast<osg::Node*>(cnode)->accept(stateToCompile);
                }
            }
        }

        const osg::Vec3f relativeViewPoint = viewPoint - worldCenter;

        if (mergeGroup->getNumChildren())
        {
            SceneUtil::Optimizer optimizer;
            if (size > 1 / 8.f)
            {
                optimizer.setViewPoint(relativeViewPoint);
                optimizer.setMergeAlphaBlending(true);
            }
            optimizer.setIsOperationPermissibleForObjectCallback(new CanOptimizeCallback);
            const unsigned int options = SceneUtil::Optimizer::FLATTEN_STATIC_TRANSFORMS
                | SceneUtil::Optimizer::REMOVE_REDUNDANT_NODES | SceneUtil::Optimizer::MERGE_GEOMETRY;

            optimizer.optimize(mergeGroup, options);

            group->addChild(mergeGroup);

            if (mDebugBatches)
            {
                DebugVisitor dv;
                mergeGroup->accept(dv);
            }
            if (compile)
            {
                stateToCompile._mode = osgUtil::GLObjectsVisitor::COMPILE_DISPLAY_LISTS;
                mergeGroup->accept(stateToCompile);
            }
        }

        osgUtil::IncrementalCompileOperation* const ico = mSceneManager->getIncrementalCompileOperation();
        if (!stateToCompile.empty() && ico)
        {
            auto compileSet = new osgUtil::IncrementalCompileOperation::CompileSet(group);
            compileSet->buildCompileMap(ico->getContextSet(), stateToCompile);
            ico->add(compileSet, false);
        }

        group->getBound();
        group->setNodeMask(Mask_Static);
        osg::BoundingBoxd chunkBounds;
        if (allInputsStatic)
        {
            PagedChunkBoundsVisitor boundsVisitor;
            group->accept(boundsVisitor);
            chunkBounds = boundsVisitor.getBounds();
        }
        if (activeGrid)
        {
            std::sort(refnums.begin(), refnums.end());
            refnums.erase(std::unique(refnums.begin(), refnums.end()), refnums.end());
            SceneUtil::addUserData(*group, std::move(refnums));
            group->addCullCallback(new SceneUtil::LightListCallback);
        }
        if ((testPagedChunks && group->getNumChildren() != 0) || !planeSources.empty())
        {
            std::stable_sort(planeSources.begin(), planeSources.end(),
                [](const auto& a, const auto& b) { return a.radius() > b.radius(); });
            group->addCullCallback(new PagedOcclusionCallback(
                mOcclusionCuller, std::move(planeSources), testPagedChunks, activeGrid, chunkBounds));
        }
        for (const auto& ref : templateRefs)
            SceneUtil::addTemplateRef(*group, ref.get());

        return group;
    }

    unsigned int ObjectPaging::getNodeMask()
    {
        return Mask_Static;
    }

    namespace
    {
        osg::Vec2f clampToCell(const osg::Vec3f& cellPos, const osg::Vec2i& cell)
        {
            return osg::Vec2f(std::clamp(cellPos.x(), static_cast<float>(cell.x()), cell.x() + 1.f),
                std::clamp(cellPos.y(), static_cast<float>(cell.y()), cell.y() + 1.f));
        }

        class CollectIntersecting
        {
        public:
            explicit CollectIntersecting(
                bool activeGridOnly, const osg::Vec3f& position, const osg::Vec2i& cell, ESM::RefId worldspace)
                : mActiveGridOnly(activeGridOnly)
                , mPosition(clampToCell(position / static_cast<float>(getCellSize(worldspace)), cell))
            {
            }

            void operator()(const ChunkId& id, osg::Object* /*obj*/)
            {
                if (mActiveGridOnly && !std::get<2>(id))
                    return;
                if (intersects(id))
                    mCollected.push_back(id);
            }

            const std::vector<ChunkId>& getCollected() const { return mCollected; }

        private:
            bool intersects(ChunkId id) const
            {
                const osg::Vec2f center = std::get<0>(id);
                const float halfSize = std::get<1>(id) / 2;
                return mPosition.x() >= center.x() - halfSize && mPosition.y() >= center.y() - halfSize
                    && mPosition.x() <= center.x() + halfSize && mPosition.y() <= center.y() + halfSize;
            }

            bool mActiveGridOnly;
            osg::Vec2f mPosition;
            std::vector<ChunkId> mCollected;
        };
    }

    bool ObjectPaging::enableObject(
        int type, ESM::RefNum refnum, const osg::Vec3f& pos, const osg::Vec2i& cell, bool enabled)
    {
        if (!typeFilter(type, false))
            return false;

        {
            std::lock_guard<std::mutex> lock(mRefTrackerMutex);
            if (enabled && !getWritableRefTracker().mDisabled.erase(refnum))
                return false;
            if (!enabled && !getWritableRefTracker().mDisabled.insert(refnum).second)
                return false;
            if (mRefTrackerLocked)
                return false;
        }

        CollectIntersecting ccf(false, pos, cell, mWorldspace);
        mCache->call(ccf);
        if (ccf.getCollected().empty())
            return false;
        for (const ChunkId& chunk : ccf.getCollected())
            mCache->removeFromObjectCache(chunk);
        return true;
    }

    bool ObjectPaging::blacklistObject(int type, ESM::RefNum refnum, const osg::Vec3f& pos, const osg::Vec2i& cell)
    {
        if (!typeFilter(type, false))
            return false;

        {
            std::lock_guard<std::mutex> lock(mRefTrackerMutex);
            if (!getWritableRefTracker().mBlacklist.insert(refnum).second)
                return false;
            if (mRefTrackerLocked)
                return false;
        }

        CollectIntersecting ccf(true, pos, cell, mWorldspace);
        mCache->call(ccf);
        if (ccf.getCollected().empty())
            return false;
        for (const ChunkId& chunk : ccf.getCollected())
            mCache->removeFromObjectCache(chunk);
        return true;
    }

    void ObjectPaging::clear()
    {
        std::lock_guard<std::mutex> lock(mRefTrackerMutex);
        mRefTrackerNew.mDisabled.clear();
        mRefTrackerNew.mBlacklist.clear();
        mRefTrackerLocked = true;
    }

    bool ObjectPaging::unlockCache()
    {
        if (!mRefTrackerLocked)
            return false;
        {
            std::lock_guard<std::mutex> lock(mRefTrackerMutex);
            mRefTrackerLocked = false;
            if (mRefTracker == mRefTrackerNew)
                return false;
            else
                mRefTracker = mRefTrackerNew;
        }
        mCache->clear();
        return true;
    }

    namespace
    {
        struct GetRefnumsFunctor
        {
            GetRefnumsFunctor(std::vector<ESM::RefNum>& output)
                : mOutput(output)
            {
            }
            void operator()(MWRender::ChunkId chunkId, osg::Object* obj)
            {
                if (!std::get<2>(chunkId))
                    return;
                const osg::Vec2f& center = std::get<0>(chunkId);
                const bool activeGrid = (center.x() > mActiveGrid.x() || center.y() > mActiveGrid.y()
                    || center.x() < mActiveGrid.z() || center.y() < mActiveGrid.w());
                if (!activeGrid)
                    return;

                if (const auto* refnums = SceneUtil::findUserData<std::vector<ESM::RefNum>>(*obj))
                    mOutput.insert(mOutput.end(), refnums->begin(), refnums->end());
            }
            osg::Vec4i mActiveGrid;
            std::vector<ESM::RefNum>& mOutput;
        };
    }

    void ObjectPaging::getPagedRefnums(const osg::Vec4i& activeGrid, std::vector<ESM::RefNum>& out)
    {
        GetRefnumsFunctor grf(out);
        grf.mActiveGrid = activeGrid;
        mCache->call(grf);
        std::sort(out.begin(), out.end());
        out.erase(std::unique(out.begin(), out.end()), out.end());
    }

    void ObjectPaging::reportStats(unsigned int frameNumber, osg::Stats* stats) const
    {
        Resource::reportStats("Object Chunk", frameNumber, mCache->getStats(), *stats);
    }

}
