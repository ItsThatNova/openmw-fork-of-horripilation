#include "programbinarycache.hpp"

#include <algorithm>
#include <format>
#include <random>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <type_traits>

#include <osg/GLExtensions>
#include <osg/State>

#include <smhasher/MurmurHash3.h>

#include <components/debug/debuglog.hpp>
#include <components/files/conversion.hpp>

#ifndef GL_NUM_PROGRAM_BINARY_FORMATS
#define GL_NUM_PROGRAM_BINARY_FORMATS 0x87FE
#endif
#ifndef GL_PROGRAM_BINARY_FORMATS
#define GL_PROGRAM_BINARY_FORMATS 0x87FF
#endif
#ifndef GL_CONTEXT_PROFILE_MASK
#define GL_CONTEXT_PROFILE_MASK 0x9126
#endif
#ifndef GL_SHADING_LANGUAGE_VERSION
#define GL_SHADING_LANGUAGE_VERSION 0x8B8C
#endif

namespace Shader
{
    namespace
    {
        // Increase when the file layout, or what goes into a key, changes.
        constexpr std::uint32_t sVersion = 1;
        constexpr std::array<char, 8> sMagic{ 'O', 'M', 'W', 'S', 'H', 'B', 'I', 'N' };

        constexpr std::uintmax_t sMaxEntrySize = 64 * 1024 * 1024;
        constexpr std::uintmax_t sMaxPreloadSize = 128 * 1024 * 1024;
        constexpr std::uintmax_t sMaxTotalSize = 256 * 1024 * 1024;

        // Stop trying when the driver refuses this many entries without having accepted one.
        constexpr unsigned sMaxRejected = 8;
        constexpr unsigned sMaxFailedWrites = 3;

        // A crash this soon after an entry was handed to the driver is blamed on the cache.
        constexpr std::chrono::seconds sGuardTime(2);

        // After this many such crashes, or sessions with refused entries, in a row the cache stays off for this driver.
        constexpr unsigned sMaxStrikes = 2;

        // Programs are mostly needed early on, later ones can be read from disk.
        constexpr std::chrono::minutes sKeepEntriesTime(10);

        constexpr std::string_view sExtension = ".bin";
        constexpr std::string_view sTemporaryExtension = ".tmp";
        constexpr std::string_view sGuardPrefix = "loading-";
        constexpr std::string_view sStrikesName = "failures";

        struct Header
        {
            std::array<char, 8> mMagic;
            std::uint32_t mVersion;
            std::uint32_t mFormat;
            std::uint64_t mSize;
            std::array<std::uint64_t, 4> mKey;
            std::array<std::uint64_t, 2> mChecksum;
        };
        static_assert(std::is_trivially_copyable_v<Header>);
        static_assert(std::has_unique_object_representations_v<Header>);

        std::array<std::uint64_t, 2> hash(const void* data, std::size_t size, std::array<std::uint64_t, 2> seed)
        {
            std::array<std::uint64_t, 2> result{ 0, 0 };
            MurmurHash3_x64_128(data, static_cast<int>(size), seed.data(), result.data());
            return result;
        }

        std::array<std::uint64_t, 2> checksum(const Header& header, const unsigned char* data)
        {
            std::array<std::uint64_t, 2> seed{ header.mFormat, header.mSize };
            seed = hash(header.mKey.data(), sizeof(header.mKey), seed);
            return hash(data, header.mSize, seed);
        }

        // Fields are preceded by their length, so that different lists of fields never give the same text.
        class KeyText
        {
        public:
            void add(std::string_view value)
            {
                mText += std::to_string(value.size());
                mText += ':';
                mText += value;
            }

            void add(std::int64_t value) { add(std::string_view(std::to_string(value))); }

            void add(const std::map<std::string, GLuint>& bindings)
            {
                add(static_cast<std::int64_t>(bindings.size()));
                for (const auto& [name, index] : bindings)
                {
                    add(name);
                    add(static_cast<std::int64_t>(index));
                }
            }

            const std::string& get() const { return mText; }

        private:
            std::string mText;
        };

        std::string_view getGlString(GLenum name)
        {
            const GLubyte* const value = glGetString(name);
            return value == nullptr ? std::string_view() : reinterpret_cast<const char*>(value);
        }

        // Errors from a refused entry must not be mistaken for somebody else's.
        void clearGlErrors()
        {
            for (int i = 0; i < 16 && glGetError() != GL_NO_ERROR; ++i)
            {
            }
        }

        bool isHex(std::string_view value)
        {
            return std::ranges::all_of(value, [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
        }

        // Only files and directories the cache itself would have named are ever touched.
        bool isEntry(const std::filesystem::path& path)
        {
            const std::string name = Files::pathToUnicodeString(path.filename());
            return name.size() == 32 + sExtension.size() && name.ends_with(sExtension)
                && isHex(std::string_view(name).substr(0, 32));
        }

        bool isTemporary(const std::filesystem::path& path)
        {
            const std::string name = Files::pathToUnicodeString(path.filename());
            return name.size() > 32 && name.ends_with(sTemporaryExtension)
                && isHex(std::string_view(name).substr(0, 32));
        }

        bool isGuard(const std::filesystem::path& path)
        {
            const std::string name = Files::pathToUnicodeString(path.filename());
            return name.size() == sGuardPrefix.size() + 8 && name.starts_with(sGuardPrefix)
                && isHex(std::string_view(name).substr(sGuardPrefix.size()));
        }

        std::vector<std::filesystem::directory_entry> list(
            const std::filesystem::path& directory, bool (*filter)(const std::filesystem::path&))
        {
            std::vector<std::filesystem::directory_entry> result;
            std::error_code ec;
            std::filesystem::directory_iterator it(directory, ec);
            for (; !ec && it != std::filesystem::directory_iterator(); it.increment(ec))
            {
                std::error_code ignored;
                if (filter(it->path()) && !it->is_symlink(ignored) && it->is_regular_file(ignored))
                    result.push_back(*it);
            }
            return result;
        }

        void removeAll(const std::filesystem::path& directory, bool (*filter)(const std::filesystem::path&))
        {
            for (const std::filesystem::directory_entry& file : list(directory, filter))
            {
                std::error_code ignored;
                std::filesystem::remove(file.path(), ignored);
            }
        }

        // Everything that decides the outcome of linking this variant in this state.
        std::optional<std::array<std::uint64_t, 4>> makeKey(
            osg::State& state, const osg::Program& program, const osg::Program::PerContextProgram& variant)
        {
            // Not used by OpenMW.
            if (program.getNumTransformFeedBackVaryings() != 0)
                return std::nullopt;
            KeyText text;
            text.add(variant.getDefineString());
            text.add(static_cast<std::int64_t>(program.getNumShaders()));
            for (unsigned i = 0; i < program.getNumShaders(); ++i)
            {
                const osg::Shader& shader = *program.getShader(i);
                // Not used by OpenMW, and they would change what is compiled without showing in the source.
                if (!shader.getShaderRequirements().empty() || !shader.getCodeInjectionMap().empty()
                    || shader.getShaderBinary() != nullptr)
                    return std::nullopt;
                std::string source = shader.getShaderSource();
                state.convertVertexShaderSourceToOsgBuiltIns(source);
                text.add(shader.getType());
                text.add(state.getDefineString(shader.getShaderDefines()));
                text.add(source);
            }
            text.add(program.getAttribBindingList());
            text.add(state.getUseVertexAttributeAliasing() ? state.getAttributeBindingList()
                                                           : osg::Program::AttribBindingList());
            text.add(program.getFragDataBindingList());
            text.add(program.getUniformBlockBindingList());
            for (const GLenum parameter :
                { GL_GEOMETRY_VERTICES_OUT_EXT, GL_GEOMETRY_INPUT_TYPE_EXT, GL_GEOMETRY_OUTPUT_TYPE_EXT })
                text.add(program.getParameter(parameter));

            const std::string& value = text.get();
            if (value.size() > sMaxEntrySize)
                return std::nullopt;
            const std::array<std::uint64_t, 2> first = hash(value.data(), value.size(), { sVersion, 0 });
            const std::array<std::uint64_t, 2> second = hash(value.data(), value.size(), { sVersion, 1 });
            return std::array<std::uint64_t, 4>{ first[0], first[1], second[0], second[1] };
        }
    }

    void ProgramBinaryCache::Timing::add(Clock::time_point start)
    {
        const double ms = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        ++mCount;
        mSum += ms;
        mMax = std::max(mMax, ms);
    }

    ProgramBinaryCache::ProgramBinaryCache(std::filesystem::path directory)
        : mRoot(std::move(directory))
    {
    }

    ProgramBinaryCache::~ProgramBinaryCache()
    {
        if (mWorker.joinable())
        {
            {
                const std::lock_guard lock(mMutex);
                mStop = true;
            }
            mCondition.notify_all();
            mWorker.join();
            mGuard.close();
            std::error_code ignored;
            std::filesystem::remove(mGuardPath, ignored);
            // Programs saved by an earlier session were loaded and nothing bad came of it.
            if (mEnabled && mPreloaded != 0 && mLoaded.mCount != 0)
                std::filesystem::remove(mDirectory / sStrikesName, ignored);
        }
        if (mLoaded.mCount + mBuilt.mCount != 0)
            Log(Debug::Info) << std::format(
                "Shader cache: loaded {} programs in {:.1f} ms (longest {:.1f}), built {} in {:.1f} ms (longest "
                "{:.1f}), copied {} for saving in {:.1f} ms (longest {:.1f}), refused by the driver {}",
                mLoaded.mCount, mLoaded.mSum, mLoaded.mMax, mBuilt.mCount, mBuilt.mSum, mBuilt.mMax, mSaved.mCount,
                mSaved.mSum, mSaved.mMax, mRejected);
    }

    bool ProgramBinaryCache::initialize(osg::State& state)
    {
        if (mInitialized)
            return mEnabled;
        mInitialized = true;

        const osg::GLExtensions& extensions = *state.get<osg::GLExtensions>();
        GLint formatCount = 0;
        if (extensions.isGetProgramBinarySupported && extensions.glGetProgramBinary != nullptr
            && extensions.glProgramBinary != nullptr && extensions.glProgramParameteri != nullptr)
            glGetIntegerv(GL_NUM_PROGRAM_BINARY_FORMATS, &formatCount);
        if (formatCount <= 0)
        {
            Log(Debug::Info) << "Shader cache: off, the driver cannot save shader programs";
            return false;
        }
        mFormats.resize(formatCount);
        glGetIntegerv(GL_PROGRAM_BINARY_FORMATS, mFormats.data());

        GLint profile = 0;
        if (extensions.glVersion >= 3.2f)
            glGetIntegerv(GL_CONTEXT_PROFILE_MASK, &profile);

        // The driver version is part of GL_VERSION with all major vendors. Should one leave it out, its refusal of
        // entries made by another version remains.
        KeyText identity;
        identity.add(static_cast<std::int64_t>(sVersion));
        identity.add(static_cast<std::int64_t>(sizeof(void*)));
        identity.add(static_cast<std::int64_t>(profile));
        for (const GLenum name : { GL_VENDOR, GL_RENDERER, GL_VERSION, GL_SHADING_LANGUAGE_VERSION })
            identity.add(getGlString(name));
        const std::array<std::uint64_t, 2> identityHash = hash(identity.get().data(), identity.get().size(), { 0, 0 });

        try
        {
            mDirectory = mRoot / std::format("{:016x}", identityHash[0]);
            std::filesystem::create_directories(mDirectory);
            if (!startGuard())
                return false;
            mForgetEntries = Clock::now() + sKeepEntriesTime;
            mWorker = std::thread([this] { run(); });
        }
        catch (const std::exception& e)
        {
            Log(Debug::Warning) << "Shader cache: off, cannot use " << mDirectory << ": " << e.what();
            return false;
        }

        Log(Debug::Info) << "Shader cache: using " << mDirectory;
        mEnabled = true;
        return true;
    }

    void ProgramBinaryCache::link(osg::State& state, osg::Program& program, osg::Program::PerContextProgram& variant,
        const std::function<void()>& compileFromSource)
    {
        // Unlike OSG, do not go on to compile the shaders: those of a program from the cache never were.
        if (!variant.needsLink())
            return;
        if (!initialize(state))
            return compileFromSource();

        const std::optional<Key> key = makeKey(state, program, variant);
        if (!key.has_value())
            return compileFromSource();

        // OSG looks for a binary on the program, but one program has a variant for each set of defines. So it is only
        // set while this variant is being linked. No other thread reads it.
        struct SetBinary
        {
            osg::Program& mProgram;
            SetBinary(osg::Program& program, osg::Program::ProgramBinary* binary)
                : mProgram(program)
            {
                mProgram.setProgramBinary(binary);
            }
            ~SetBinary() { mProgram.setProgramBinary(nullptr); }
        };

        if (std::optional<Entry> entry = take(*key))
        {
            const Clock::time_point start = Clock::now();
            osg::ref_ptr<osg::Program::ProgramBinary> binary = new osg::Program::ProgramBinary;
            binary->setFormat(entry->mFormat);
            binary->assign(static_cast<unsigned>(entry->mData.size()), entry->mData.data());
            beginLoad();
            {
                const SetBinary scope(program, binary);
                variant.linkProgram(state);
            }
            endLoad();
            if (variant.loadedBinary())
            {
                mLoaded.add(start);
                return;
            }

            // OSG has then tried to link the shaders, which are not compiled yet, and has reported that failure.
            ++mRejected;
            Log(Debug::Info) << "Shader cache: the driver refused a saved program, building it from source. A failure "
                                "to link it reported just before this is expected.";
            clearGlErrors();
            variant.requestLink();
            addTask([path = getPath(*key)] {
                std::error_code ignored;
                std::filesystem::remove(path, ignored);
            });
            if (mRejected >= sMaxRejected && mLoaded.mCount == 0)
            {
                Log(Debug::Warning) << "Shader cache: off for this session, the driver refuses saved programs. They "
                                       "are deleted; if this happens again, the cache stays off.";
                mEnabled = false;
                // The driver may have changed without saying so, then new entries will work.
                addTask([this] {
                    writeStrikes(readStrikes() + 1);
                    removeAll(mDirectory, isEntry);
                });
                return compileFromSource();
            }
        }

        {
            const Clock::time_point start = Clock::now();
            // An empty binary makes OSG tell the driver that the result will be retrieved.
            const osg::ref_ptr<osg::Program::ProgramBinary> empty = new osg::Program::ProgramBinary;
            const SetBinary scope(program, empty);
            compileFromSource();
            mBuilt.add(start);
        }
        if (!variant.isLinked())
            return;

        const Clock::time_point start = Clock::now();
        const osg::ref_ptr<osg::Program::ProgramBinary> binary = variant.compileProgramBinary(state);
        if (binary == nullptr || binary->getSize() == 0 || binary->getSize() > sMaxEntrySize)
            return;
        Entry entry;
        entry.mFormat = binary->getFormat();
        entry.mData.assign(binary->getData(), binary->getData() + binary->getSize());
        mSaved.add(start);
        addTask([this, key = *key, entry = std::move(entry)] { write(key, entry); });
    }

    std::optional<ProgramBinaryCache::Entry> ProgramBinaryCache::take(const Key& key)
    {
        std::optional<Entry> result;
        {
            const std::lock_guard lock(mMutex);
            const auto found = mEntries.find(key);
            if (found != mEntries.end())
            {
                result = std::move(found->second);
                mEntries.erase(found);
            }
            if (Clock::now() > mForgetEntries)
                mEntries.clear();
        }
        // Not preloaded yet, or used before.
        if (!result.has_value())
            result = read(key);
        if (!result.has_value())
            return std::nullopt;
        // The driver must not be given a format it does not know.
        if (std::ranges::find(mFormats, static_cast<GLint>(result->mFormat)) == mFormats.end())
            return std::nullopt;
        // Keeps entries in use from being pruned.
        addTask([path = getPath(key)] {
            std::error_code ignored;
            std::filesystem::last_write_time(path, std::filesystem::file_time_type::clock::now(), ignored);
        });
        return result;
    }

    std::filesystem::path ProgramBinaryCache::getPath(const Key& key) const
    {
        return mDirectory / std::format("{:016x}{:016x}{}", key[0], key[1], sExtension);
    }

    std::optional<ProgramBinaryCache::Entry> ProgramBinaryCache::read(const Key& key) const
    {
        const std::filesystem::path path = getPath(key);
        std::ifstream stream(path, std::ios::binary);
        if (!stream)
            return std::nullopt;

        Header header;
        std::error_code ec;
        const std::uintmax_t fileSize = std::filesystem::file_size(path, ec);
        if (!ec && stream.read(reinterpret_cast<char*>(&header), sizeof(header)) && header.mMagic == sMagic
            && header.mVersion == sVersion && header.mKey == key && header.mSize != 0 && header.mSize <= sMaxEntrySize
            && fileSize == sizeof(header) + header.mSize)
        {
            Entry entry;
            entry.mFormat = header.mFormat;
            entry.mData.resize(header.mSize);
            if (stream.read(reinterpret_cast<char*>(entry.mData.data()), header.mSize)
                && checksum(header, entry.mData.data()) == header.mChecksum)
                return entry;
        }

        Log(Debug::Info) << "Shader cache: ignoring damaged file " << path;
        return std::nullopt;
    }

    void ProgramBinaryCache::write(const Key& key, const Entry& entry)
    {
        if (mFailedWrites >= sMaxFailedWrites)
            return;

        Header header{};
        header.mMagic = sMagic;
        header.mVersion = sVersion;
        header.mFormat = entry.mFormat;
        header.mSize = entry.mData.size();
        header.mKey = key;
        header.mChecksum = checksum(header, entry.mData.data());

        // Written under another name first, so that a file with the final name is always complete.
        const std::filesystem::path path = getPath(key);
        std::filesystem::path temporary = path;
        temporary.replace_extension(std::format(".{:08x}{}", std::random_device()(), sTemporaryExtension));
        std::error_code ec;
        {
            std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
            stream.write(reinterpret_cast<const char*>(&header), sizeof(header));
            stream.write(reinterpret_cast<const char*>(entry.mData.data()), entry.mData.size());
            stream.close();
            if (!stream)
                ec = std::make_error_code(std::errc::io_error);
        }
        if (!ec)
            std::filesystem::rename(temporary, path, ec);
        if (!ec)
            return;

        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        ++mFailedWrites;
        Log(Debug::Warning) << "Shader cache: cannot write " << path << ": " << ec.message()
                            << (mFailedWrites >= sMaxFailedWrites ? ". Not saving any more programs." : "");
    }

    bool ProgramBinaryCache::startGuard()
    {
        bool crashed = false;
        for (const std::filesystem::directory_entry& file : list(mDirectory, isGuard))
        {
            char state = '0';
            std::ifstream(file.path(), std::ios::binary).get(state);
            // Windows does not let go of the file of an instance that is still running.
            std::error_code ec;
            if (std::filesystem::remove(file.path(), ec) && state == '1')
                crashed = true;
        }

        unsigned strikes = readStrikes();
        if (crashed)
        {
            writeStrikes(++strikes);
            Log(Debug::Warning) << "Shader cache: a session ended while or right after loading a saved program, "
                                   "deleting the saved programs";
            removeAll(mDirectory, isEntry);
        }
        if (strikes >= sMaxStrikes)
        {
            Log(Debug::Warning) << "Shader cache: off, saved programs do not work with this driver. It stays off until "
                                   "the driver changes or "
                                << mDirectory << " is deleted.";
            return false;
        }

        mGuardPath = mDirectory / std::format("{}{:08x}", sGuardPrefix, std::random_device()());
        mGuard.open(mGuardPath, std::ios::binary | std::ios::trunc);
        mGuard.put('0').flush();
        if (!mGuard)
            throw std::runtime_error("cannot write to the directory");
        return true;
    }

    unsigned ProgramBinaryCache::readStrikes() const
    {
        unsigned result = 0;
        std::ifstream(mDirectory / sStrikesName) >> result;
        return result;
    }

    void ProgramBinaryCache::writeStrikes(unsigned value) const
    {
        std::ofstream(mDirectory / sStrikesName, std::ios::trunc) << value;
    }

    void ProgramBinaryCache::beginLoad()
    {
        const std::lock_guard lock(mMutex);
        mLoading = true;
        if (!mGuardActive)
            writeGuard(true);
    }

    void ProgramBinaryCache::endLoad()
    {
        {
            const std::lock_guard lock(mMutex);
            mLoading = false;
            mLastLoad = Clock::now();
        }
        mCondition.notify_all();
    }

    // Flushing hands the byte to the operating system, where it outlives a crash of this process.
    void ProgramBinaryCache::writeGuard(bool active)
    {
        mGuardActive = active;
        mGuard.seekp(0);
        mGuard.put(active ? '1' : '0').flush();
    }

    void ProgramBinaryCache::addTask(std::function<void()> task)
    {
        {
            const std::lock_guard lock(mMutex);
            mTasks.push_back(std::move(task));
        }
        mCondition.notify_all();
    }

    void ProgramBinaryCache::run()
    {
        try
        {
            preload();
            prune();
        }
        catch (const std::exception& e)
        {
            Log(Debug::Warning) << "Shader cache: failed to read saved programs: " << e.what();
        }

        std::unique_lock lock(mMutex);
        while (true)
        {
            if (!mTasks.empty())
            {
                const std::function<void()> task = std::move(mTasks.front());
                mTasks.pop_front();
                lock.unlock();
                try
                {
                    task();
                }
                catch (const std::exception& e)
                {
                    Log(Debug::Warning) << "Shader cache: " << e.what();
                }
                lock.lock();
                continue;
            }
            if (mStop || (mGuardActive && !mLoading && Clock::now() >= mLastLoad + sGuardTime))
            {
                writeGuard(false);
                if (mStop)
                    return;
                continue;
            }
            if (mGuardActive && !mLoading)
                mCondition.wait_until(lock, mLastLoad + sGuardTime);
            else
                mCondition.wait(lock);
        }
    }

    void ProgramBinaryCache::preload()
    {
        const Clock::time_point start = Clock::now();
        std::uintmax_t size = 0;
        for (const std::filesystem::directory_entry& file : list(mDirectory, isEntry))
        {
            {
                const std::lock_guard lock(mMutex);
                if (mStop)
                    return;
            }
            Header header;
            std::optional<Entry> entry;
            if (std::ifstream(file.path(), std::ios::binary).read(reinterpret_cast<char*>(&header), sizeof(header))
                && getPath(header.mKey) == file.path())
                entry = read(header.mKey);
            if (!entry.has_value())
            {
                std::error_code ignored;
                std::filesystem::remove(file.path(), ignored);
                continue;
            }
            if (size + entry->mData.size() > sMaxPreloadSize)
                break;
            size += entry->mData.size();
            ++mPreloaded;
            const std::lock_guard lock(mMutex);
            mEntries.emplace(header.mKey, std::move(*entry));
        }
        const double ms = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        Log(Debug::Info) << std::format(
            "Shader cache: read {} saved programs, {:.1f} MB, in {:.0f} ms in the background", mPreloaded,
            size / (1024.0 * 1024.0), ms);
    }

    void ProgramBinaryCache::prune() const
    {
        struct File
        {
            std::filesystem::file_time_type mTime;
            std::uintmax_t mSize;
            std::filesystem::path mPath;
        };
        std::vector<File> files;
        std::uintmax_t total = 0;
        const auto now = std::filesystem::file_time_type::clock::now();

        std::error_code ec;
        std::filesystem::directory_iterator it(mRoot, ec);
        for (; !ec && it != std::filesystem::directory_iterator(); it.increment(ec))
        {
            std::error_code ignored;
            const std::string name = Files::pathToUnicodeString(it->path().filename());
            if (name.size() != 16 || !isHex(name) || it->is_symlink(ignored) || !it->is_directory(ignored))
                continue;
            for (const std::filesystem::directory_entry& file : list(it->path(), isTemporary))
            {
                // Left behind by a session that was killed. A recent one may belong to another running instance.
                std::error_code error;
                const auto time = file.last_write_time(error);
                if (!error && now - time > std::chrono::hours(1))
                    std::filesystem::remove(file.path(), error);
            }
            for (const std::filesystem::directory_entry& file : list(it->path(), isEntry))
            {
                std::error_code error;
                const auto time = file.last_write_time(error);
                const std::uintmax_t size = error ? 0 : file.file_size(error);
                if (error)
                    continue;
                total += size;
                files.push_back({ time, size, file.path() });
            }
        }

        if (total <= sMaxTotalSize)
            return;
        std::ranges::sort(files, {}, &File::mTime);
        unsigned count = 0;
        for (const File& file : files)
        {
            if (total <= sMaxTotalSize)
                break;
            std::error_code error;
            if (std::filesystem::remove(file.mPath, error))
            {
                total -= file.mSize;
                ++count;
            }
        }
        Log(Debug::Info) << "Shader cache: removed the " << count << " least recently used programs";
    }

    CachedProgram::CachedProgram(std::weak_ptr<ProgramBinaryCache> cache)
        : mCache(std::move(cache))
    {
    }

    CachedProgram::CachedProgram(
        std::weak_ptr<ProgramBinaryCache> cache, const osg::Program& other, const osg::CopyOp& copyop)
        : osg::Program(other, copyop)
        , mCache(std::move(cache))
    {
    }

    CachedProgram::CachedProgram(const CachedProgram& other, const osg::CopyOp& copyop)
        : CachedProgram(other.mCache, other, copyop)
    {
    }

    void CachedProgram::compileGLObjects(osg::State& state) const
    {
        const std::shared_ptr<ProgramBinaryCache> cache = mCache.lock();
        if (cache == nullptr || getNumShaders() == 0)
            return osg::Program::compileGLObjects(state);
        cache->link(
            state, const_cast<CachedProgram&>(*this), *getPCP(state), [&] { osg::Program::compileGLObjects(state); });
    }
}
