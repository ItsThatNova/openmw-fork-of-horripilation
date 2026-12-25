// Added by ItsThatNova, 2026-12-24. See FORK-NOTES.md.
#include "performancereporter.hpp"

#include <components/debug/debuglog.hpp>
#include <components/settings/values.hpp>
#include <components/version/version.hpp>

#include <osg/Stats>
#include <osgViewer/Viewer>

#include <array>
#include <cerrno>
#include <format>
#include <system_error>
#include <thread>
#include <utility>

namespace OMW
{
    namespace
    {
        constexpr std::array<std::pair<std::string_view, const char*>, 11> sGameParts{ {
            { "input", "input_time_taken" },
            { "sound", "sound_time_taken" },
            { "Lua sync", "luasyncupdate_time_taken" },
            { "game state", "state_time_taken" },
            { "scripts", "script_time_taken" },
            { "characters", "mechanics_time_taken" },
            { "physics", "physics_time_taken" },
            { "world", "world_time_taken" },
            { "interface", "gui_time_taken" },
            { "scene update", "Update traversal time taken" },
            { "crosshair target", "focusobject_time_taken" },
        } };

        std::array<std::pair<osg::Stats*, const char*>, 5> getSwitches(osgViewer::Viewer& viewer)
        {
            osg::Stats* const viewerStats = viewer.getViewerStats();
            osg::Stats* const cameraStats = viewer.getCamera()->getStats();
            return { { { viewerStats, "engine" }, { viewerStats, "frame_rate" }, { viewerStats, "update" },
                { cameraStats, "rendering" }, { cameraStats, "gpu" } } };
        }

        std::optional<double> getMilliseconds(const osg::Stats& stats, unsigned int frameNumber, const char* name)
        {
            double value = 0;
            if (!stats.getAttribute(frameNumber, name, value))
                return std::nullopt;
            return value * 1000;
        }

        std::string onOff(bool value)
        {
            return value ? "on" : "off";
        }
    }

    void PerformanceReporter::prepare(osgViewer::Viewer& viewer)
    {
        for (const auto& [stats, name] : getSwitches(viewer))
            stats->collectStats(name, false);
    }

    PerformanceReporter::PerformanceReporter(osgViewer::Viewer& viewer, std::filesystem::path path, System system)
        : mViewer(viewer)
        , mPath(std::move(path))
        , mSystem(std::move(system))
    {
    }

    PerformanceReporter::~PerformanceReporter()
    {
        if (mEnabled)
            stop();
    }

    void PerformanceReporter::start()
    {
        for (const auto& [stats, name] : getSwitches(mViewer))
            mPreviousSwitches.push_back(stats->collectStats(name));

        mLastUpdate = Clock::now();
        mLastFrame = mViewer.getFrameStamp()->getFrameNumber();
        mNextFrame = mLastFrame;

        // Switched off and on again: continue the same report
        if (mReport.has_value())
            return;

        mStream.open(mPath, std::ios_base::out | std::ios_base::trunc);
        if (!mStream.is_open())
        {
            Log(Debug::Warning) << "Failed to open the performance report: " << std::generic_category().message(errno);
            return;
        }
        mStart = mLastUpdate;
        mReport.emplace(mStream);
        Log(Debug::Info) << "Writing a performance report to: " << mPath;
    }

    void PerformanceReporter::stop()
    {
        if (mReport.has_value())
        {
            addFramesBefore(mLastFrame);
            mReport->writeSummary();
        }
        std::size_t i = 0;
        for (const auto& [stats, name] : getSwitches(mViewer))
            stats->collectStats(name, mPreviousSwitches[i++]);
        mPreviousSwitches.clear();
    }

    void PerformanceReporter::update(bool enabled, std::string_view place)
    {
        if (enabled != mEnabled)
        {
            mEnabled = enabled;
            if (enabled)
                start();
            else
                stop();
        }
        if (!enabled || !mReport.has_value())
            return;

        // Every time, because closing the F3 display switches them off
        std::size_t i = 0;
        for (const auto& [stats, name] : getSwitches(mViewer))
        {
            if (!stats->collectStats(name))
            {
                stats->collectStats(name, true);
                mPreviousSwitches[i] = false;
            }
            ++i;
        }

        const Clock::time_point now = Clock::now();
        const unsigned int frame = mViewer.getFrameStamp()->getFrameNumber();
        const double time = std::chrono::duration<double>(now - mStart).count();

        // Loading screens and the like draw frames of their own in between
        if (frame > mLastFrame + 1)
        {
            addFramesBefore(mLastFrame);
            mReport->addPause(time, std::chrono::duration<double>(now - mLastUpdate).count());
            mNextFrame = frame;
        }
        mFrameStarts[frame % mFrameStarts.size()] = { time, place };
        mLastFrame = frame;
        mLastUpdate = now;

        if (now - mLastFacts >= std::chrono::seconds(1))
        {
            mReport->setFacts(getFacts());
            mLastFacts = now;
        }
        if (frame >= sFrameDelay)
            addFramesBefore(frame - sFrameDelay + 1);
    }

    void PerformanceReporter::addFramesBefore(unsigned int frameNumber)
    {
        for (; mNextFrame < frameNumber; ++mNextFrame)
            addFrame(mNextFrame);
    }

    void PerformanceReporter::addFrame(unsigned int frameNumber)
    {
        const osg::Stats& viewerStats = *mViewer.getViewerStats();
        const osg::Stats& cameraStats = *mViewer.getCamera()->getStats();

        const std::optional<double> duration = getMilliseconds(viewerStats, frameNumber, "Frame duration");
        if (!duration.has_value())
            return;

        Misc::PerformanceFrame frame;
        frame.mEnd = getFrameStart(frameNumber + 1).mTime;
        frame.mDuration = *duration;
        frame.mCull = getMilliseconds(cameraStats, frameNumber, "Cull traversal time taken");
        frame.mDraw = getMilliseconds(cameraStats, frameNumber, "Draw traversal time taken");
        frame.mGpu = getMilliseconds(cameraStats, frameNumber, "GPU draw time taken");
        frame.mLua = getMilliseconds(viewerStats, frameNumber, "lua_time_taken");
        for (const auto& [name, attribute] : sGameParts)
        {
            const std::optional<double> value = getMilliseconds(viewerStats, frameNumber, attribute);
            if (!value.has_value())
                continue;
            frame.mGame = frame.mGame.value_or(0) + *value;
            frame.mParts.emplace_back(name, *value);
        }
        mReport->setPlace(getFrameStart(frameNumber).mPlace);
        mReport->addFrame(std::move(frame));
    }

    // Everything the report says about the PC and the settings. Keep personal data out: no paths, no names of files,
    // mods or shaders, and no setting that holds free text.
    Misc::PerformanceReport::Facts PerformanceReporter::getFacts() const
    {
        const auto& video = Settings::video();
        const auto& shadows = Settings::shadows();
        const auto& shaders = Settings::shaders();
        const auto& terrain = Settings::terrain();
        const auto& water = Settings::water();
        const auto& camera = Settings::camera();
        const auto& models = Settings::models();
        const auto& postProcessing = Settings::postProcessing();

        const int vsync = static_cast<int>(video.mVsyncMode.get());
        const int windowMode = static_cast<int>(video.mWindowMode.get());

        Misc::PerformanceReport::Facts facts;
        facts.emplace_back("Version",
            std::format("FoH Edition {}, OpenMW {}, {}", Version::getForkVersion(), Version::getVersion(),
                Version::getCommitHash().substr(0, 10)));
        facts.emplace_back("Graphics card", mSystem.mRenderer);
        facts.emplace_back("Graphics driver", mSystem.mDriver);
        facts.emplace_back("Processor threads", std::to_string(std::thread::hardware_concurrency()));
        facts.emplace_back("Number of content files", std::to_string(mSystem.mContentFiles));
        facts.emplace_back("Resolution", std::format("{}x{}", video.mResolutionX.get(), video.mResolutionY.get()));
        facts.emplace_back(
            "Window", windowMode == 0 ? "fullscreen" : windowMode == 1 ? "windowed fullscreen" : "windowed");
        facts.emplace_back("V-Sync", vsync == 0 ? "off" : vsync == 1 ? "on" : "adaptive");
        facts.emplace_back("Frame rate limit", std::format("{:.0f}", video.mFramerateLimit.get()));
        facts.emplace_back("Antialiasing", std::to_string(video.mAntialiasing));
        facts.emplace_back("Viewing distance", std::format("{:.0f}", camera.mViewingDistance.get()));
        facts.emplace_back("Occlusion Culling", onOff(camera.mOcclusionCulling));
        facts.emplace_back("Buildings Hide Objects Behind Them", onOff(camera.mOcclusionCullingPlanes));
        facts.emplace_back("Skip Hidden Shadows", onOff(camera.mOcclusionCullingShadowCasters));
        facts.emplace_back("Smooth Model Loading", onOff(models.mUseVertexBuffers));
        facts.emplace_back("Faster Model Drawing", onOff(models.mUseVertexArrayObjects));
        facts.emplace_back("Shader Cache", onOff(shaders.mProgramCache));
        facts.emplace_back("Shadows", onOff(shadows.mEnableShadows));
        facts.emplace_back("Shadows of actors, player, objects, terrain, indoors",
            std::format("{}, {}, {}, {}, {}", onOff(shadows.mActorShadows), onOff(shadows.mPlayerShadows),
                onOff(shadows.mObjectShadows), onOff(shadows.mTerrainShadows), onOff(shadows.mEnableIndoorShadows)));
        facts.emplace_back("Shadows of distant actors", onOff(shadows.mDistantActorShadows));
        facts.emplace_back(
            "Smallest distant shadow caster", std::format("{:.0f}", shadows.mDistantShadowMinimumSize.get()));
        facts.emplace_back("Shadow maps",
            std::format("{}, {} pixels wide", shadows.mNumberOfShadowMaps.get(), shadows.mShadowMapResolution.get()));
        facts.emplace_back("Shadow softness", std::to_string(shadows.mShadowSoftness));
        facts.emplace_back("Stable shadows", onOff(shadows.mStableShadowMaps));
        facts.emplace_back("Shadow distance", std::format("{:.0f}", shadows.mMaximumShadowMapDistance.get()));
        facts.emplace_back("Clustered lighting", onOff(shaders.mClusteredLighting));
        facts.emplace_back("Per pixel lighting", onOff(shaders.mForcePerPixelLighting));
        facts.emplace_back("Lights per object", std::to_string(shaders.mMaxLights));
        facts.emplace_back("Distant terrain", onOff(terrain.mDistantTerrain));
        facts.emplace_back("Object paging, also nearby",
            std::format("{}, {}", onOff(terrain.mObjectPaging), onOff(terrain.mObjectPagingActiveGrid)));
        facts.emplace_back("Groundcover", onOff(Settings::groundcover().mEnabled));
        facts.emplace_back("Water shader, refraction, reflection detail",
            std::format("{}, {}, {}", onOff(water.mShader), onOff(water.mRefraction), water.mReflectionDetail.get()));
        facts.emplace_back("Post processing", onOff(postProcessing.mEnabled));
        facts.emplace_back("Number of post processing shaders", std::to_string(postProcessing.mChain.get().size()));
        return facts;
    }
}
