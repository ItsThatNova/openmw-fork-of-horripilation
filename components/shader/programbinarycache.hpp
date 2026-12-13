#ifndef OPENMW_COMPONENTS_SHADER_PROGRAMBINARYCACHE_H
#define OPENMW_COMPONENTS_SHADER_PROGRAMBINARYCACHE_H

#include <array>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include <osg/Program>

namespace osg
{
    class State;
}

namespace Shader
{
    /// @brief Keeps linked shader programs on disk, so that later sessions do not have to compile them again.
    /// @par The cache is only ever a shortcut. An entry is found by a hash of everything that goes into the link (final
    /// source, defines, bindings) and lives in a directory named after the driver that made it, so a change of shaders,
    /// settings, graphics card or driver simply finds nothing. Damaged entries are dropped before the driver sees them
    /// and entries the driver refuses are built from source again.
    class ProgramBinaryCache
    {
    public:
        explicit ProgramBinaryCache(std::filesystem::path directory);
        ~ProgramBinaryCache();

        ProgramBinaryCache(const ProgramBinaryCache&) = delete;
        ProgramBinaryCache& operator=(const ProgramBinaryCache&) = delete;

        /// Link one variant of a program from the cache, or with compileFromSource, whose result is then saved.
        /// @note To be called with the graphics context current, from one thread at a time.
        void link(osg::State& state, osg::Program& program, osg::Program::PerContextProgram& variant,
            const std::function<void()>& compileFromSource);

    private:
        using Clock = std::chrono::steady_clock;
        using Key = std::array<std::uint64_t, 4>;

        struct Entry
        {
            GLenum mFormat = 0;
            std::vector<unsigned char> mData;
        };

        struct Timing
        {
            unsigned mCount = 0;
            double mSum = 0;
            double mMax = 0;

            void add(Clock::time_point start);
        };

        bool initialize(osg::State& state);
        std::optional<Entry> take(const Key& key);

        std::filesystem::path getPath(const Key& key) const;
        std::optional<Entry> read(const Key& key) const;
        void write(const Key& key, const Entry& entry);

        bool startGuard();
        void beginLoad();
        void endLoad();
        void writeGuard(bool active);
        unsigned readStrikes() const;
        void writeStrikes(unsigned value) const;

        void addTask(std::function<void()> task);
        void run();
        void preload();
        void prune() const;

        const std::filesystem::path mRoot;

        // Used by the graphics thread only, or set before the worker starts.
        bool mInitialized = false;
        bool mEnabled = false;
        std::filesystem::path mDirectory;
        std::vector<GLint> mFormats;
        unsigned mRejected = 0;
        Timing mLoaded;
        Timing mBuilt;
        Timing mSaved;

        // Used by the worker only.
        unsigned mFailedWrites = 0;
        unsigned mPreloaded = 0;

        std::mutex mMutex;
        std::condition_variable mCondition;
        std::map<Key, Entry> mEntries;
        std::deque<std::function<void()>> mTasks;
        std::filesystem::path mGuardPath;
        std::ofstream mGuard;
        bool mGuardActive = false;
        bool mLoading = false;
        Clock::time_point mLastLoad;
        Clock::time_point mForgetEntries;
        bool mStop = false;
        std::thread mWorker;
    };

    /// @brief A program that is linked through the cache, if there is one.
    class CachedProgram : public osg::Program
    {
    public:
        CachedProgram() = default;
        explicit CachedProgram(std::weak_ptr<ProgramBinaryCache> cache);
        CachedProgram(std::weak_ptr<ProgramBinaryCache> cache, const osg::Program& other, const osg::CopyOp& copyop);
        CachedProgram(const CachedProgram& other, const osg::CopyOp& copyop = osg::CopyOp::SHALLOW_COPY);

        META_Object(Shader, CachedProgram)

        void compileGLObjects(osg::State& state) const override;

    private:
        std::weak_ptr<ProgramBinaryCache> mCache;
    };
}

#endif
