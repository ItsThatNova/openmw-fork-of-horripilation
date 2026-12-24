// Added by ItsThatNova, 2026-12-23. See FORK-NOTES.md.
#include <components/misc/performancereport.hpp>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <sstream>
#include <string>

namespace
{
    using namespace testing;
    using Misc::PerformanceFrame;
    using Misc::PerformanceReport;

    struct PerformanceReportTest : Test
    {
        std::ostringstream mStream;
        PerformanceReport mReport{ mStream };
        double mEnd = 0;

        PerformanceReportTest()
        {
            mReport.setPlace("outdoors");
            mStream.str({});
        }

        PerformanceFrame makeFrame(double duration)
        {
            mEnd += duration / 1000;
            PerformanceFrame frame;
            frame.mEnd = mEnd;
            frame.mDuration = duration;
            return frame;
        }

        void addFrames(int count, double duration)
        {
            for (int i = 0; i < count; ++i)
                mReport.addFrame(makeFrame(duration));
        }
    };

    TEST_F(PerformanceReportTest, shouldSummarizeByItselfAfterTenSeconds)
    {
        addFrames(79, 125);
        EXPECT_EQ(mStream.str(), "");
        addFrames(1, 125);
        EXPECT_EQ(mStream.str(), "10.0 s, outdoors: 8 FPS, frame 125.0 / 125.0\n");
    }

    TEST_F(PerformanceReportTest, shouldWriteOnlyMeasuredTimes)
    {
        PerformanceFrame frame = makeFrame(20);
        frame.mCull = 5.25;
        frame.mGpu = 10;
        mReport.addFrame(frame);
        mReport.writeSummary();
        EXPECT_EQ(mStream.str(), "0.0 s, outdoors: 50 FPS, frame 20.0 / 20.0, cull 5.2 / 5.2, GPU 10.0 / 10.0\n");
    }

    TEST_F(PerformanceReportTest, shouldListHitchWithItsLongerParts)
    {
        addFrames(50, 20);
        PerformanceFrame hitch = makeFrame(200);
        hitch.mGame = 100.5;
        hitch.mParts = { { "scripts", 0.5 }, { "world", 80 }, { "physics", 20 } };
        mReport.addFrame(hitch);
        mReport.writeSummary();
        EXPECT_THAT(mStream.str(), HasSubstr("    hitch at 1.2 s: 200 ms, game 100 (world 80, physics 20)\n"));
    }

    TEST_F(PerformanceReportTest, shouldNotCallEveryFrameOfASlowGameAHitch)
    {
        addFrames(20, 250);
        mReport.writeSummary();
        EXPECT_THAT(mStream.str(), HasSubstr("4 FPS"));
        EXPECT_THAT(mStream.str(), Not(HasSubstr("hitch")));
    }

    TEST_F(PerformanceReportTest, shouldListLongestHitchesInOrder)
    {
        addFrames(100, 10);
        for (int i = 0; i < 7; ++i)
            mReport.addFrame(makeFrame(100 + 10 * i));
        mReport.writeSummary();
        const std::string text = mStream.str();
        EXPECT_THAT(text, HasSubstr("    and 2 shorter hitches\n"));
        EXPECT_THAT(text, Not(HasSubstr(": 110 ms")));
        EXPECT_LT(text.find(": 120 ms"), text.find(": 160 ms"));
    }

    TEST_F(PerformanceReportTest, shouldStartNewSummaryInAnotherPlace)
    {
        addFrames(10, 20);
        mReport.setPlace("indoors");
        addFrames(10, 40);
        mReport.addPause(3, 1.5);
        EXPECT_EQ(mStream.str(),
            "0.2 s, outdoors: 50 FPS, frame 20.0 / 20.0\n"
            "0.6 s, indoors: 25 FPS, frame 40.0 / 40.0\n"
            "3.0 s: pause of 1.5 s\n");
    }

    TEST_F(PerformanceReportTest, shouldWriteOnlyChangedFacts)
    {
        mReport.setFacts({ { "Shadows", "on" }, { "V-Sync", "on" } });
        mReport.setFacts({ { "Shadows", "on" }, { "V-Sync", "on" } });
        mReport.setFacts({ { "Shadows", "off" }, { "V-Sync", "on" } });
        EXPECT_EQ(mStream.str(), "Shadows: on\nV-Sync: on\n\nChanged settings\nShadows: off\n\n");
    }

    TEST_F(PerformanceReportTest, shouldStopAtSizeLimit)
    {
        for (int i = 0; i < 100000; ++i)
            mReport.addPause(i, 1);
        EXPECT_LT(mStream.str().size(), PerformanceReport::sMaxSize + 200);
        EXPECT_THAT(mStream.str(), EndsWith("ends here.\n"));
    }

    TEST(GetGraphicsCardNameTest, shouldLeaveOutDetailsInBrackets)
    {
        EXPECT_EQ(Misc::getGraphicsCardName("AMD Radeon RX 6800 (radeonsi, navi21, DRM 3.57, 6.8.0-jane-pc)"),
            "AMD Radeon RX 6800");
        EXPECT_EQ(Misc::getGraphicsCardName("Intel(R) UHD Graphics 630"), "Intel(R) UHD Graphics 630");
    }

    TEST(SanitizeDriverTextTest, shouldKeepPrintableAsciiAndLimitLength)
    {
        EXPECT_EQ(Misc::sanitizeDriverText("Card 5070/PCIe\n\xc3\xa9"), "Card 5070/PCIe???");
        EXPECT_EQ(Misc::sanitizeDriverText(std::string(500, 'a')).size(), 120);
    }
}
