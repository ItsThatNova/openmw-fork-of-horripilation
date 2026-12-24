// Added by ItsThatNova, 2026-12-23. See FORK-NOTES.md.
#ifndef OPENMW_PERFORMANCEREPORTER_H
#define OPENMW_PERFORMANCEREPORTER_H

#include <components/misc/performancereport.hpp>

#include <array>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace osgViewer
{
    class Viewer;
}

namespace OMW
{
    /// Feeds the performance report from the times the F3 display uses, while "performance report" is on.
    class PerformanceReporter
    {
    public:
        /// The values of the report that stay the same while the game runs.
        struct System
        {
            std::string mRenderer;
            std::string mDriver;
            std::size_t mContentFiles = 0;
        };

        /// To be called before the first frame is drawn, because the draw thread reads the switches this adds.
        static void prepare(osgViewer::Viewer& viewer);

        PerformanceReporter(osgViewer::Viewer& viewer, std::filesystem::path path, System system);
        ~PerformanceReporter();

        PerformanceReporter(const PerformanceReporter&) = delete;
        PerformanceReporter& operator=(const PerformanceReporter&) = delete;

        /// Call once per frame of the main loop, right after the viewer was advanced to it.
        void update(bool enabled, std::string_view place);

    private:
        using Clock = std::chrono::steady_clock;

        struct FrameStart
        {
            double mTime = 0; // Seconds since the report was started
            std::string_view mPlace;
        };

        // Graphics card times arrive a few frames late. OSG keeps the last 25 frames.
        static constexpr unsigned int sFrameDelay = 8;

        void start();
        void stop();
        void addFrame(unsigned int frameNumber);
        void addFramesBefore(unsigned int frameNumber);
        const FrameStart& getFrameStart(unsigned int frameNumber) const
        {
            return mFrameStarts[frameNumber % mFrameStarts.size()];
        }
        Misc::PerformanceReport::Facts getFacts() const;

        osgViewer::Viewer& mViewer;
        const std::filesystem::path mPath;
        const System mSystem;
        std::ofstream mStream;
        std::optional<Misc::PerformanceReport> mReport;
        std::vector<bool> mPreviousSwitches;
        bool mEnabled = false;
        Clock::time_point mStart;
        Clock::time_point mLastUpdate;
        Clock::time_point mLastFacts;
        unsigned int mLastFrame = 0;
        unsigned int mNextFrame = 0;
        std::array<FrameStart, sFrameDelay + 1> mFrameStarts;
    };
}

#endif
