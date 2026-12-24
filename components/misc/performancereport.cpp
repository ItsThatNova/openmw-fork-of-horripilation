// Added by ItsThatNova, 2026-12-23. See FORK-NOTES.md.
#include "performancereport.hpp"

#include <algorithm>
#include <format>
#include <ostream>

namespace Misc
{
    namespace
    {
        constexpr std::string_view sHeader
            = "Performance report\n"
              "\n"
              "The game never sends this file anywhere. It has no user name, folder paths, mod names, saves or\n"
              "character details.\n"
              "\n"
              "Times are in milliseconds, as typical / slowest 1% of the frames.\n"
              "  frame  from one frame to the next, including any wait for V-Sync or a frame rate limit\n"
              "  game   scripts, physics, characters and so on\n"
              "  cull   working out what has to be drawn\n"
              "  draw   handing it to the graphics driver\n"
              "  GPU    the graphics card's own work\n"
              "  Lua    Lua scripts of the game and of mods, usually at the same time as cull\n"
              "A hitch is a frame that took much longer than usual. Its cause can be in the frame before it.\n"
              "Loading screens, saving, videos and message boxes are listed as pauses.\n"
              "\n";

        constexpr double sMinHitch = 33;
        constexpr std::size_t sMaxHitches = 5;
        constexpr double sMinListedPart = 1;

        // Nearest rank. Sorts the values.
        double percentile(std::vector<double>& values, double fraction)
        {
            std::sort(values.begin(), values.end());
            return values[static_cast<std::size_t>(fraction * static_cast<double>(values.size() - 1) + 0.5)];
        }

        template <class Get>
        void appendTimes(
            std::string& out, std::string_view name, const std::vector<PerformanceFrame>& frames, Get&& get)
        {
            std::vector<double> values;
            values.reserve(frames.size());
            for (const PerformanceFrame& frame : frames)
                if (const std::optional<double> value = get(frame))
                    values.push_back(*value);
            if (values.empty())
                return;
            const double typical = percentile(values, 0.5);
            out += std::format(", {} {:.1f} / {:.1f}", name, typical, percentile(values, 0.99));
        }

        void appendHitch(std::string& out, const PerformanceFrame& frame)
        {
            out += std::format("    hitch at {:.1f} s: {:.0f} ms", frame.mEnd, frame.mDuration);
            const auto append = [&](std::string_view name, const std::optional<double>& value) {
                if (value.has_value())
                    out += std::format(", {} {:.0f}", name, *value);
            };
            append("cull", frame.mCull);
            append("draw", frame.mDraw);
            append("GPU", frame.mGpu);
            append("Lua", frame.mLua);
            append("game", frame.mGame);
            std::string_view separator = " (";
            for (const auto& [name, value] : frame.mParts)
            {
                if (value < sMinListedPart)
                    continue;
                out += std::format("{}{} {:.0f}", separator, name, value);
                separator = ", ";
            }
            out += separator == ", " ? ")\n" : "\n";
        }
    }

    PerformanceReport::PerformanceReport(std::ostream& stream)
        : mStream(stream)
    {
        write(std::string(sHeader));
    }

    void PerformanceReport::write(const std::string& text)
    {
        if (mSize >= sMaxSize)
            return;
        mStream << text;
        mSize += text.size();
        if (mSize >= sMaxSize)
            mStream << "The report has reached its size limit and ends here.\n";
        mStream.flush();
    }

    void PerformanceReport::setFacts(Facts facts)
    {
        std::string out;
        for (const auto& fact : facts)
            if (std::find(mFacts.begin(), mFacts.end(), fact) == mFacts.end())
                out += std::format("{}: {}\n", fact.first, fact.second);
        if (out.empty())
            return;
        // The frames so far belong to the old values
        writeSummary();
        if (!mFacts.empty())
            out.insert(0, "Changed settings\n");
        mFacts = std::move(facts);
        write(out + "\n");
    }

    void PerformanceReport::setPlace(std::string_view place)
    {
        if (place == mPlace)
            return;
        writeSummary();
        mPlace = place;
    }

    void PerformanceReport::addFrame(PerformanceFrame frame)
    {
        mSeconds += frame.mDuration / 1000;
        mFrames.push_back(std::move(frame));
        if (mSeconds >= sSummarySeconds)
            writeSummary();
    }

    void PerformanceReport::addPause(double end, double seconds)
    {
        writeSummary();
        write(std::format("{:.1f} s: pause of {:.1f} s\n", end, seconds));
    }

    void PerformanceReport::writeSummary()
    {
        if (mFrames.empty())
            return;

        std::vector<double> durations;
        durations.reserve(mFrames.size());
        for (const PerformanceFrame& frame : mFrames)
            durations.push_back(frame.mDuration);
        const double typical = percentile(durations, 0.5);

        std::string out = std::format("{:.1f} s, {}: {:.0f} FPS", mFrames.back().mEnd, mPlace,
            mSeconds > 0 ? static_cast<double>(mFrames.size()) / mSeconds : 0);
        appendTimes(out, "frame", mFrames, [](const auto& v) { return std::optional<double>(v.mDuration); });
        appendTimes(out, "game", mFrames, [](const auto& v) { return v.mGame; });
        appendTimes(out, "cull", mFrames, [](const auto& v) { return v.mCull; });
        appendTimes(out, "draw", mFrames, [](const auto& v) { return v.mDraw; });
        appendTimes(out, "GPU", mFrames, [](const auto& v) { return v.mGpu; });
        appendTimes(out, "Lua", mFrames, [](const auto& v) { return v.mLua; });
        out += '\n';

        // The longest few, in the order they happened
        const double threshold = std::max(sMinHitch, 2 * typical);
        std::erase_if(mFrames, [&](const auto& v) { return v.mDuration <= threshold; });
        const std::size_t total = mFrames.size();
        if (total > sMaxHitches)
        {
            std::sort(mFrames.begin(), mFrames.end(),
                [](const auto& l, const auto& r) { return l.mDuration > r.mDuration; });
            mFrames.resize(sMaxHitches);
            std::sort(
                mFrames.begin(), mFrames.end(), [](const auto& l, const auto& r) { return l.mEnd < r.mEnd; });
        }
        for (const PerformanceFrame& frame : mFrames)
            appendHitch(out, frame);
        if (total > sMaxHitches)
            out += std::format("    and {} shorter hitches\n", total - sMaxHitches);

        mFrames.clear();
        mSeconds = 0;
        write(out);
    }

    std::string sanitizeDriverText(std::string_view text)
    {
        constexpr std::size_t maxLength = 120;
        std::string result(text.substr(0, maxLength));
        std::replace_if(result.begin(), result.end(), [](char c) { return c < ' ' || c > '~'; }, '?');
        return result;
    }

    std::string getGraphicsCardName(std::string_view renderer)
    {
        return sanitizeDriverText(renderer.substr(0, renderer.find(" (")));
    }
}
