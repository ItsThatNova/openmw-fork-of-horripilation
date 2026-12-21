#ifndef OPENMW_COMPONENTS_SCENEUTIL_SKINNINGSTATS_H
#define OPENMW_COMPONENTS_SCENEUTIL_SKINNINGSTATS_H

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>

namespace SceneUtil
{
    /// Time and amount of CPU skinning and morphing done while culling a frame. Only collected while per-frame
    /// stats are written to a file (OPENMW_OSG_STATS_FILE); otherwise the only cost is one check per mesh.
    /// Atomic because some OSG threading models cull on more than one thread.
    struct SkinningCounter
    {
        std::atomic<std::int64_t> mNanoseconds{ 0 };
        std::atomic<std::int64_t> mMeshes{ 0 };
        std::atomic<std::int64_t> mVertices{ 0 };
        /// Sets of vertices sharing the same bone weights (skinning) or applied morph targets (morphing).
        std::atomic<std::int64_t> mGroups{ 0 };

        void reset()
        {
            mNanoseconds.store(0, std::memory_order_relaxed);
            mMeshes.store(0, std::memory_order_relaxed);
            mVertices.store(0, std::memory_order_relaxed);
            mGroups.store(0, std::memory_order_relaxed);
        }
    };

    struct SkinningStats
    {
        std::atomic<bool> mEnabled{ false };
        SkinningCounter mRig;
        SkinningCounter mMorph;
        /// osgAnimation models, skinned by OSG's own code
        SkinningCounter mOsgaRig;

        void reset()
        {
            mRig.reset();
            mMorph.reset();
            mOsgaRig.reset();
        }

        static SkinningStats& instance()
        {
            static SkinningStats sInstance;
            return sInstance;
        }
    };

    /// Times one mesh. Nothing is counted unless stop is called.
    class SkinningTimer
    {
    public:
        explicit SkinningTimer(SkinningCounter& counter)
            : mCounter(SkinningStats::instance().mEnabled.load(std::memory_order_relaxed) ? &counter : nullptr)
        {
            if (mCounter != nullptr)
                mStart = std::chrono::steady_clock::now();
        }

        void stop(std::size_t vertices, std::size_t groups)
        {
            if (mCounter == nullptr)
                return;
            const auto elapsed = std::chrono::steady_clock::now() - mStart;
            mCounter->mNanoseconds.fetch_add(
                std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count(), std::memory_order_relaxed);
            mCounter->mMeshes.fetch_add(1, std::memory_order_relaxed);
            mCounter->mVertices.fetch_add(static_cast<std::int64_t>(vertices), std::memory_order_relaxed);
            mCounter->mGroups.fetch_add(static_cast<std::int64_t>(groups), std::memory_order_relaxed);
        }

    private:
        SkinningCounter* mCounter;
        std::chrono::steady_clock::time_point mStart;
    };
}

#endif
