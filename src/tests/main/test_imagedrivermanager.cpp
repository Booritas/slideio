#include <gtest/gtest.h>
#include <atomic>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <thread>

#include "slideio/core/imagedriver.hpp"
#include "slideio/slideio/imagedrivermanager.hpp"
#include "slideio/slideio/slideio.hpp"
#include "slideio/slideio/slideio_def.hpp"
#include "tests/testlib/testtools.hpp"


GTEST_TEST(ImageDriverManager, getDriverIDs)
{
    std::vector<std::string> driverIDs = slideio::ImageDriverManager::getDriverIDs();
    EXPECT_FALSE(driverIDs.empty());
}

GTEST_TEST(ImageDriverManager, getDriversGlobal)
{
    auto drivers = slideio::getDriverIDs();
    EXPECT_FALSE(drivers.empty());
}

TEST(ImageDriverManager, openSlide)
{
    std::string path = TestTools::getTestImagePath("gdal", "img_2448x2448_3x8bit_SRC_RGB_ducks.png");
    SLIDEIO_SKIP_IF_IMAGE_MISSING(path);
    std::shared_ptr<slideio::CVSlide> slide = slideio::ImageDriverManager::openSlide(path, "GDAL");
    ASSERT_NE(slide, nullptr);
    const int numScenes = slide->getNumScenes();
    ASSERT_EQ(numScenes, 1);
    std::shared_ptr<slideio::CVScene> scene = slide->getScene(0);
    ASSERT_NE(scene, nullptr);
    const cv::Rect sceneRect = scene->getRect();
    const int sceneWidth = sceneRect.width;
    const int sceneHeight = sceneRect.height;
    const int blockWidth = sceneWidth / 2;
    const int blockHeight = sceneHeight / 2;
    const int blockOriginX = sceneWidth / 4;
    const int blockOriginY = sceneHeight / 4;
    cv::Rect blockRect(blockOriginX, blockOriginY, blockWidth, blockHeight);
    const std::tuple<int, int> blockSize(blockWidth, blockHeight);
    const int numChannels = scene->getNumChannels();
    cv::Mat raster;
    scene->readBlock(blockRect, raster);
}

TEST(ImageDriverManager, findDriver)
{
    typedef std::pair<std::string, std::string> TestEntity;
    std::list<TestEntity> testList = {
        TestEntity("GDAL", TestTools::getTestImagePath("gdal", "img_2448x2448_3x8bit_SRC_RGB_ducks.png")),
        TestEntity("GDAL", TestTools::getTestImagePath("gdal", "Airbus_Pleiades_50cm_8bit_RGB_Yogyakarta.jpg")),
        TestEntity("AFI", TestTools::getTestImagePath("afi", "fs.afi")),
        TestEntity("CZI", TestTools::getTestImagePath("czi", "pJP31mCherry.czi")),
        TestEntity("DCM", TestTools::getTestImagePath("dcm", "CT-MONO2-12-lomb-an2")),
        TestEntity("DCM", TestTools::getTestImagePath("dcm", "barre.dev/OT-MONO2-8-hip.dcm")),
        TestEntity("NDPI", TestTools::getTestImagePath("hamamatsu", "test3-DAPI-2-(387).ndpi")),
        TestEntity("SCN", TestTools::getTestImagePath("scn", "Leica-Fluorescence-1.scn")),
        TestEntity("SVS", TestTools::getTestImagePath("svs", "CMU-1-Small-Region.svs")),
        TestEntity("ZVI", TestTools::getTestImagePath("svs", "TOMMAlexaFluor647.zvi")),
        // MRXS is chosen by name, before GDAL, whether or not the bundle is on this machine.
        TestEntity("MRXS", TestTools::getTestImagePath("mirax/openslide/CMU-1-Saved-1_16", "CMU-1-Saved-1_16.mrxs")),
        TestEntity("MRXS", TestTools::getTestImagePath("mirax/openslide/CMU-1-Saved-1_16/CMU-1-Saved-1_16", "Slidedat.ini")),
        // BIF is chosen by name too: the structural probe runs in openFile.
        TestEntity("BIF", TestTools::getTestImagePath("bif/openslide", "Ventana-1.bif")),
        // LIF is chosen by name too, before GDAL.
        TestEntity("LIF", TestTools::getTestImagePath("lif/bioformats/michael", "PR2729_frameOrderCombinedScanTypes.lif")),
        // ND2 is chosen by name too, before GDAL.
        TestEntity("ND2", TestTools::getTestImagePath("nd2/maxime", "BF007.nd2"))
    };
    for(const auto& entity: testList) {
        auto driverId = std::get<0>(entity);
        auto path = std::get<1>(entity);
        auto driver = slideio::ImageDriverManager::findDriver(path);
        EXPECT_TRUE(driver.get() != nullptr);
        if(driver.get()!=nullptr) {
            EXPECT_EQ(driverId, driver->getID());
        }
    }

}

TEST(ImageDriverManager, getVersion)
{
	// Compared against the macro rather than a literal: the version is already
	// stated in CMakeLists.txt and slideio_def.hpp, and configure fails if those
	// two disagree, so a literal here is a fourth statement outside that check --
	// which is how it came to still read 2.9.2 at 2.10.0. What this asserts is
	// that the string crosses the library boundary intact: the test links against
	// the header while getVersion() returns the copy compiled into slideio.
	std::string version = slideio::ImageDriverManager::getVersion();
	EXPECT_EQ(version, SLIDEIO_VERSION);
	EXPECT_FALSE(version.empty());
}
namespace
{
    std::string errorOf(const std::function<void()>& call)
    {
        try {
            call();
        }
        catch (const std::exception& e) {
            return e.what();
        }
        return "";
    }
}

TEST(ImageDriverManagerOptions, aKeyWithoutADriverPrefixIsRejected)
{
    const std::string message = errorOf([] {
        slideio::ImageDriverManager::openSlide("missing.svs", "SVS", {{"crop", "1"}});
    });
    EXPECT_NE(std::string::npos, message.find("names no driver")) << message;
    EXPECT_NE(std::string::npos, message.find("crop")) << message;
}

TEST(ImageDriverManagerOptions, anUnknownDriverPrefixIsRejected)
{
    const std::string message = errorOf([] {
        slideio::ImageDriverManager::openSlide("missing.mrxs", "AUTO", {{"mrsx.crop_to_content", "1"}});
    });
    EXPECT_NE(std::string::npos, message.find("unknown driver 'mrsx'")) << message;
}

TEST(ImageDriverManagerOptions, theChosenDriverReceivesItsKeysCaseInsensitivelyByPrefix)
{
    // SVS takes no options: its base openFile rejects the key before touching the file.
    const std::string message = errorOf([] {
        slideio::ImageDriverManager::openSlide("missing.svs", "SVS", {{"Svs.x", "1"}});
    });
    EXPECT_NE(std::string::npos, message.find("has no open option 'svs.x'")) << message;
}

TEST(ImageDriverManagerOptions, validationRunsBeforeTheFileIsTouched)
{
    const std::string message = errorOf([] {
        slideio::openSlide("Z:/no/such/dir/x.mrxs", "AUTO", {{"nosuch.x", "1"}});
    });
    EXPECT_NE(std::string::npos, message.find("unknown driver 'nosuch'")) << message;
}

namespace
{
    // Runs in a child process (see the death-test style below). What matters is
    // that the first touch of ImageDriverManager in that process comes from
    // several threads at once: nothing here has called into it yet.
    void firstTouchFromManyThreads()
    {
        constexpr int threadCount = 16;
        std::atomic<int> ready{0};
        std::atomic<bool> go{false};
        std::vector<std::vector<std::string>> seen(threadCount);
        std::vector<std::thread> threads;
        for (int i = 0; i < threadCount; ++i) {
            threads.emplace_back([&, i] {
                ++ready;
                while (!go.load()) {
                }
                seen[i] = slideio::ImageDriverManager::getDriverIDs();
            });
        }
        while (ready.load() < threadCount) {
        }
        go = true;
        for (auto& t : threads) {
            t.join();
        }
        const std::vector<std::string> complete = slideio::ImageDriverManager::getDriverIDs();
        int wrong = 0;
        for (int i = 0; i < threadCount; ++i) {
            if (seen[i] != complete) {
                ++wrong;
                std::cerr << "thread " << i << " saw " << seen[i].size() << " of "
                          << complete.size() << " drivers\n";
            }
        }
        if (wrong == 0) {
            std::cerr << "every thread saw all " << complete.size() << " drivers\n";
        }
        std::exit(wrong == 0 ? 0 : 1);
    }
}

// Every other test in this binary has initialised the driver map long before
// this one runs, so the race it guards -- initialize() populating the static
// map while another thread reads it -- can only be reproduced in a process
// where nothing has touched the map yet. The threadsafe death-test style gives
// exactly that: the child is re-executed from scratch, not forked, and runs
// nothing but this test up to the statement under test. The suite is in the
// corpus-free CI filter, including the ThreadSanitizer run, which reports the
// race even on an interleaving where every thread happens to see a full list.
TEST(ImageDriverManagerInit, concurrentFirstCallsAllSeeEveryDriver)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_EXIT(firstTouchFromManyThreads(), testing::ExitedWithCode(0), "every thread saw all");
}
