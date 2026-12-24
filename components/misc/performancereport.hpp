// Added by ItsThatNova, 2026-12-23. See FORK-NOTES.md.
#ifndef OPENMW_COMPONENTS_MISC_PERFORMANCEREPORT_H
#define OPENMW_COMPONENTS_MISC_PERFORMANCEREPORT_H

#include <cstddef>
#include <iosfwd>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Misc
{
    /// Times of one rendered frame in milliseconds. A time that was not measured is left empty.
    struct PerformanceFrame
    {
        double mEnd = 0; // Seconds since the report was started
        double mDuration = 0;
        std::optional<double> mGame; // The main thread's work before culling
        std::optional<double> mCull;
        std::optional<double> mDraw;
        std::optional<double> mGpu;
        std::optional<double> mLua; // Usually on a thread of its own, while the frame is culled
        std::vector<std::pair<std::string_view, double>> mParts; // What the game time is made of
    };

    /// Writes a short, readable summary of frame times. Players may post it in public, so it must never contain
    /// anything personal: pass it only values picked one by one, never paths, file names or names from game data.
    /// Names are kept as views, so they have to be literals.
    class PerformanceReport
    {
    public:
        using Facts = std::vector<std::pair<std::string_view, std::string>>;

        static constexpr double sSummarySeconds = 10;
        static constexpr std::size_t sMaxSize = 1024 * 1024;

        explicit PerformanceReport(std::ostream& stream);

        /// Writes the facts that are new or have changed.
        void setFacts(Facts facts);

        /// Where the following frames are rendered, such as "outdoors".
        void setPlace(std::string_view place);

        void addFrame(PerformanceFrame frame);
        /// Time without frames of the main loop, such as a loading screen.
        void addPause(double end, double seconds);

        /// Summarizes the frames since the last summary. Done by itself every sSummarySeconds.
        void writeSummary();

    private:
        void write(const std::string& text);

        std::ostream& mStream;
        std::size_t mSize = 0;
        Facts mFacts;
        std::string_view mPlace;
        std::vector<PerformanceFrame> mFrames;
        double mSeconds = 0;
    };

    /// Printable ASCII only and of limited length, for text that comes from a graphics driver.
    std::string sanitizeDriverText(std::string_view text);

    /// The OpenGL renderer without the details in brackets. On Linux these can include the name of the kernel, which
    /// may be a custom one.
    std::string getGraphicsCardName(std::string_view renderer);
}

#endif
