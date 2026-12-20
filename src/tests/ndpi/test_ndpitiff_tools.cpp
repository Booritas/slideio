#include <gtest/gtest.h>
#include "slideio/drivers/ndpi/ndpitifftools.hpp"
#include "slideio/drivers/ndpi/ndpilibtiff.hpp"
#include "tests/testlib/testtools.hpp"
#include <memory>
#include <string>
#include <opencv2/imgproc.hpp>
#include <slideio/slideio/imagedrivermanager.hpp>

#include "slideio/drivers/ndpi/ndpifile.hpp"
#include "slideio/imagetools/imagetools.hpp"
#include "slideio/core/tools/tools.hpp"
#include "slideio/drivers/ndpi/ndpitiffkeeper.hpp"
#include "slideio/drivers/ndpi/ndpitiffmessagehandler.hpp"
// Fixture generation only, for the colour-profile tests below.
#include "slideio/imagetools/icctransform.hpp"
#include "slideio/core/tools/tempfile.hpp"
#include "tests/ndpi/synthetic_tiff.hpp"

class NDPITiffToolsTests : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        slideio::ImageDriverManager::setLogLevel("ERROR");
        // These tests call NDPITiffTools directly, without going through
        // NDPIImageDriver, which is otherwise where the NDPI libtiff fork's handlers
        // get installed. Without this, a run that reaches this suite before any
        // NDPIImageDriver has been constructed sends libtiff warnings straight to
        // stderr instead of through SLIDEIO_LOG, past the ERROR level set above.
        slideio::installNDPITiffMessageHandlers();
    }
};

TEST_F(NDPITiffToolsTests, scanFile)
{
    std::string filePath = TestTools::getTestImagePath("hamamatsu", "2017-02-27 15.29.08.ndpi");
    SLIDEIO_SKIP_IF_IMAGE_MISSING(filePath);
    slideio::NDPIFile file;
    file.init(filePath);
    const std::vector<slideio::NDPITiffDirectory>& dirs = file.directories();
    int dirCount = (int)dirs.size();
    ASSERT_EQ(dirCount, 5);
    const slideio::NDPITiffDirectory& dir = dirs[0];
    EXPECT_EQ(dir.width, 11520);
    EXPECT_EQ(dir.height, 9984);
    EXPECT_FALSE(dir.tiled);
    EXPECT_EQ(dir.rowsPerStrip, 9984);
    EXPECT_EQ(dir.channels, 3);
    EXPECT_EQ(dir.bitsPerSample, 8);
    EXPECT_EQ(dir.description.size(), 0);
    EXPECT_EQ(dir.userLabel.size(), 0);
    EXPECT_NE(dir.comments.size(), 0);
    EXPECT_EQ(dir.dataType, slideio::DataType::DT_Byte);
    EXPECT_EQ(dir.getType(), slideio::NDPITiffDirectory::Type::SingleStripeMCU);
    const slideio::NDPITiffDirectory& dir5 = dirs[4];
    EXPECT_EQ(dir5.width, 599);
    EXPECT_EQ(dir5.height, 204);
    EXPECT_FALSE(dir5.tiled);
    EXPECT_EQ(dir5.tileWidth, 0);
    EXPECT_EQ(dir5.tileHeight, 0);
    EXPECT_EQ(dir5.channels, 1);
    EXPECT_EQ(dir5.bitsPerSample, 8);
    EXPECT_EQ(dir5.description.size(), 0);
    EXPECT_TRUE(dir5.interleaved);
    EXPECT_DOUBLE_EQ(0.00012820512820512821, dir5.res.x);
    EXPECT_DOUBLE_EQ(0.00012820512820512821, dir5.res.y);
    EXPECT_EQ((uint32_t)1, dir5.compression);
    EXPECT_EQ(dir5.getType(), slideio::NDPITiffDirectory::Type::SingleStripe);
}

TEST_F(NDPITiffToolsTests, readRegularStripedDir)
{
    std::string filePath = TestTools::getTestImagePath("hamamatsu", "openslide/CMU-1.ndpi");
    SLIDEIO_SKIP_IF_IMAGE_MISSING(filePath);
    std::string testFilePath = TestTools::getTestImagePath("hamamatsu", "openslide/CMU-1-dir.png");
    SLIDEIO_SKIP_IF_IMAGE_MISSING(testFilePath);
    slideio::NDPIFile file;
    file.init(filePath);
    const std::vector<slideio::NDPITiffDirectory>& dirs = file.directories();
    int dirCount = (int)dirs.size();
    int dirIndex = 3;
    cv::Mat dirRaster;
    slideio::NDPITIFFKeeper tiff(filePath);
    ASSERT_TRUE(tiff.isValid());
    auto& dir = dirs[dirIndex];
    slideio::NDPITiffTools::readStripedDir(tiff.getHandle(), dir, dirRaster);
    EXPECT_EQ(dirRaster.rows, dir.height);
    EXPECT_EQ(dirRaster.cols, dir.width);
    cv::Mat testRaster;
    TestTools::readPNG(testFilePath, testRaster);
    cv::cvtColor(testRaster, testRaster, cv::COLOR_BGRA2BGR);
    cv::Mat diff = dirRaster != testRaster;
    //TestTools::showRaster(dirRaster);
    double sim = slideio::ImageTools::computeSimilarity2(dirRaster, testRaster);
    EXPECT_GE(sim, 0.99);
}

TEST_F(NDPITiffToolsTests, readRegularStrip)
{
    std::string filePath = TestTools::getTestImagePath("hamamatsu", "openslide/CMU-1.ndpi");
    SLIDEIO_SKIP_IF_IMAGE_MISSING(filePath);
    std::string testFilePath = TestTools::getTestImagePath("hamamatsu", "openslide/CMU-1-dir.png");
    SLIDEIO_SKIP_IF_IMAGE_MISSING(testFilePath);
    slideio::NDPITIFFKeeper tiff(filePath);
    ASSERT_TRUE(tiff.isValid());
    int dirIndex = 3;
    slideio::NDPITiffDirectory dir;
    slideio::NDPITiffTools::scanTiffDirTags(tiff.getHandle(), dirIndex, 0, dir);
    dir.dataType = slideio::DataType::DT_Byte;
    const std::vector<int> channelIndices = { 0,1,2 };
    cv::Mat stripRaster;
    slideio::NDPITiffTools::scanTiffDirTags(tiff.getHandle(), 0, 0, dir);
    slideio::NDPITiffTools::scanTiffDirTags(tiff.getHandle(), dirIndex, 0, dir);
    slideio::NDPITiffTools::readStripe(tiff.getHandle(), dir, 0, channelIndices, stripRaster);
    EXPECT_EQ(stripRaster.rows, dir.rowsPerStrip);
    EXPECT_EQ(stripRaster.cols, dir.width);
    cv::Mat testRaster;
    TestTools::readPNG(testFilePath, testRaster);
    cv::cvtColor(testRaster, testRaster, cv::COLOR_BGRA2RGB);
    double similarity = slideio::ImageTools::computeSimilarity2(stripRaster, testRaster);
    //TestTools::showRaster(stripRaster);
    //TestTools::showRaster(testRaster);
    EXPECT_GT(similarity, 0.99);
}


TEST_F(NDPITiffToolsTests, readTile)
{
    std::string filePath = TestTools::getTestImagePath("hamamatsu", "DM0014 - 2020-04-02 10.25.21.ndpi");
    SLIDEIO_SKIP_IF_IMAGE_MISSING(filePath);
    std::string testFilePath = TestTools::getTestImagePath("hamamatsu", "DM0014 - 2020-04-02 10.25.21-tile.png");
    SLIDEIO_SKIP_IF_IMAGE_MISSING(testFilePath);
    slideio::NDPIFile file;
    file.init(filePath);
    const std::vector<slideio::NDPITiffDirectory>& dirs = file.directories();
    int dirCount = (int)dirs.size();

    slideio::NDPITIFFKeeper tiff(filePath);
    ASSERT_TRUE(tiff.isValid());
    const int dirIndex = 3;
    const int tileIndex = 306;
    cv::Mat tileRaster;
    const slideio::NDPITiffDirectory& dir = dirs[dirIndex];
    const std::vector<int> channelIndices = { 0,1,2 };
    slideio::NDPITiffTools::readTile(tiff.getHandle(), dir, tileIndex, channelIndices, tileRaster);
    EXPECT_EQ(tileRaster.rows, dir.tileHeight);
    EXPECT_EQ(tileRaster.cols, dir.tileWidth);
    // TestTools::showRaster(tileRaster);
    // TestTools::writePNG(tileRaster, testFilePath);
    cv::Mat testRaster;
    TestTools::readPNG(testFilePath, testRaster);
    TestTools::compareRasters(tileRaster, testRaster);
}

TEST_F(NDPITiffToolsTests, compupteTileCounts)
{
    slideio::NDPITiffDirectory dir;
    dir.width = 1000;
    dir.height = 2000;
    dir.tileHeight = 100;
    dir.tileWidth = 100;
    cv::Size counts = slideio::NDPITiffTools::computeTileCounts(dir);
    EXPECT_EQ(10, counts.width);
    EXPECT_EQ(20, counts.height);
    dir.width = 999;
    dir.height = 1960;
    counts = slideio::NDPITiffTools::computeTileCounts(dir);
    EXPECT_EQ(10, counts.width);
    EXPECT_EQ(20, counts.height);
    dir.width = 50;
    dir.height = 50;
    counts = slideio::NDPITiffTools::computeTileCounts(dir);
    EXPECT_EQ(1, counts.width);
    EXPECT_EQ(1, counts.height);
    dir.width = 101;
    dir.height = 50;
    counts = slideio::NDPITiffTools::computeTileCounts(dir);
    EXPECT_EQ(2, counts.width);
    EXPECT_EQ(1, counts.height);
    dir.width = 50;
    dir.height = 101;
    counts = slideio::NDPITiffTools::computeTileCounts(dir);
    EXPECT_EQ(1, counts.width);
    EXPECT_EQ(2, counts.height);
}

TEST_F(NDPITiffToolsTests, compupteTileSize)
{
    slideio::NDPITiffDirectory dir;
    dir.width = 1000;
    dir.height = 1500;
    dir.tileHeight = 100;
    dir.tileWidth = 150;
    cv::Size size = slideio::NDPITiffTools::computeTileSize(dir, 0);
    EXPECT_EQ(150, size.width);
    EXPECT_EQ(100, size.height);

    dir.width = 99;
    dir.height = 85;
    dir.tileHeight = 100;
    dir.tileWidth = 150;
    size = slideio::NDPITiffTools::computeTileSize(dir, 0);
    EXPECT_EQ(99, size.width);
    EXPECT_EQ(85, size.height);

    dir.width = 101;
    dir.height = 151;
    dir.tileHeight = 100;
    dir.tileWidth = 150;
    EXPECT_ANY_THROW(slideio::NDPITiffTools::computeTileSize(dir, 3));

    dir.height = 151;
    dir.width = 101;
    dir.tileHeight = 150;
    dir.tileWidth = 100;
    size = slideio::NDPITiffTools::computeTileSize(dir, 3);
    EXPECT_EQ(1, size.width);
    EXPECT_EQ(1, size.height);

    dir.height = 151;
    dir.width = 301;
    dir.tileHeight = 150;
    dir.tileWidth = 100;
    size = slideio::NDPITiffTools::computeTileSize(dir, 5);
    EXPECT_EQ(100, size.width);
    EXPECT_EQ(1, size.height);
}

TEST_F(NDPITiffToolsTests, computeStripHeight)
{
    slideio::NDPITiffDirectory dir;
    dir.width = 1000;
    dir.height = 1500;
    dir.rowsPerStrip = 100;
    int lines = slideio::NDPITiffTools::computeStripHeight(dir.height,dir.rowsPerStrip, 0);
    EXPECT_EQ(100, lines);
    dir.width = 1000;
    dir.height = 101;
    dir.rowsPerStrip = 100;
    lines = slideio::NDPITiffTools::computeStripHeight(dir.height, dir.rowsPerStrip, 1);
    EXPECT_EQ(1, lines);
}


TEST_F(NDPITiffToolsTests, readScanlines)
{
    std::string filePath = TestTools::getTestImagePath("hamamatsu", "openslide/CMU-1.ndpi");
    SLIDEIO_SKIP_IF_IMAGE_MISSING(filePath);
    std::string testFilePath = TestTools::getTestImagePath("hamamatsu", "openslide/CMU-1-scanline.png");
    SLIDEIO_SKIP_IF_IMAGE_MISSING(testFilePath);
    slideio::NDPITIFFKeeper tiff(filePath);
    ASSERT_TRUE(tiff.isValid());
    int dirIndex = 3;
    slideio::NDPITiffDirectory dir;
    slideio::NDPITiffTools::scanTiffDirTags(tiff.getHandle(), dirIndex, 0, dir);
    dir.dataType = slideio::DataType::DT_Byte;
    const std::vector<int> channelIndices = { 0,1,2 };
    cv::Mat stripRaster;
    slideio::NDPITiffTools::scanTiffDirTags(tiff.getHandle(), 0, 0, dir);
    slideio::NDPITiffTools::scanTiffDirTags(tiff.getHandle(), dirIndex, 0, dir);
    const int numberScanlines = 300;
    const int firstScanline = 200;
    std::unique_ptr<FILE, slideio::Tools::FileDeleter> sfile(slideio::Tools::openFile(filePath, "rb"));
    ASSERT_NE(sfile.get(), nullptr);
    slideio::NDPITiffTools::readJpegScanlines(tiff.getHandle(), sfile.get(), dir, firstScanline,
                                              numberScanlines, channelIndices, stripRaster);
    EXPECT_EQ(numberScanlines, stripRaster.rows);
    EXPECT_EQ(dir.width, stripRaster.cols);
    //slideio::NDPITestTools::writePNG(stripRaster, testFilePath);
    cv::Mat testRaster;
    TestTools::readPNG(testFilePath, testRaster);
    cv::cvtColor(testRaster, testRaster, cv::COLOR_BGRA2BGR);
    TestTools::compareRasters(testRaster, stripRaster);
    //showRaster(stripRaster);
}


TEST_F(NDPITiffToolsTests, readRegularStripedDir2)
{
    std::string filePath = TestTools::getTestImagePath("hamamatsu", "2017-02-27 15.29.08.ndpi");
    SLIDEIO_SKIP_IF_IMAGE_MISSING(filePath);
    std::string testFilePath = TestTools::getTestImagePath("hamamatsu", "2017-02-27 15.29.08-2.png");
    SLIDEIO_SKIP_IF_IMAGE_MISSING(testFilePath);
    slideio::NDPIFile file;
    file.init(filePath);
    const std::vector<slideio::NDPITiffDirectory>& dirs = file.directories();
    int dirCount = (int)dirs.size();
    slideio::NDPITIFFKeeper tiff(filePath);
    ASSERT_TRUE(tiff.isValid());
    int dirIndex = 2;
    slideio::NDPITiffDirectory dir;
    slideio::NDPITiffTools::scanTiffDirTags(tiff.getHandle(), dirIndex, 0, dir);
    dir.dataType = slideio::DataType::DT_Byte;
    cv::Mat dirRaster;
    slideio::NDPITiffTools::readStripedDir(tiff.getHandle(), dir, dirRaster);
    EXPECT_EQ(dirRaster.rows, dir.height);
    EXPECT_EQ(dirRaster.cols, dir.width);
    cv::Mat testRaster;
    TestTools::readPNG(testFilePath, testRaster);
    cv::cvtColor(testRaster, testRaster, cv::COLOR_BGRA2BGR);
    double similarity = slideio::ImageTools::computeSimilarity2(dirRaster, testRaster);
    EXPECT_GT(similarity, 0.98);
}


TEST_F(NDPITiffToolsTests, readScanlinesDNLMarker)
{
    std::string filePath = TestTools::getTestImagePath("hamamatsu", "HE_Hamamatsu.ndpi");
    SLIDEIO_SKIP_IF_IMAGE_MISSING(filePath);
    std::string testFilePath = TestTools::getTestImagePath("hamamatsu", "HE_Hamamatsu-roi.png");
    SLIDEIO_SKIP_IF_IMAGE_MISSING(testFilePath);
    slideio::NDPITIFFKeeper tiff(filePath);
    ASSERT_TRUE(tiff.isValid());
    int dirIndex = 0;
    slideio::NDPITiffDirectory dir;
    slideio::NDPITiffTools::scanTiffDirTags(tiff.getHandle(), dirIndex, 0, dir);
    dir.dataType = slideio::DataType::DT_Byte;
    const std::vector<int> channelIndices = { 0,1,2 };
    cv::Mat stripRaster;
    cv::Rect roi = { dir.width / 2, dir.height / 2, 400, 300 };
    slideio::NDPITiffTools::readJpegDirectoryRegion(tiff.getHandle(), filePath, roi, dir, channelIndices, stripRaster);
    EXPECT_EQ(roi.height, stripRaster.rows);
    EXPECT_EQ(roi.width, stripRaster.cols);
    //slideio::NDPITestTools::writePNG(stripRaster, testFilePath);
    cv::Mat testRaster;
    TestTools::readPNG(testFilePath, testRaster);
    TestTools::compareRasters(testRaster, stripRaster);
    //showRaster(stripRaster);
}

TEST_F(NDPITiffToolsTests, readScanlinesDNLMarkerSingleChannel)
{
    std::string filePath = TestTools::getTestImagePath("hamamatsu", "HE_Hamamatsu.ndpi");
    SLIDEIO_SKIP_IF_IMAGE_MISSING(filePath);
    std::string testFilePath = TestTools::getTestImagePath("hamamatsu", "HE_Hamamatsu-roi-gray.png");
    SLIDEIO_SKIP_IF_IMAGE_MISSING(testFilePath);
    slideio::NDPITIFFKeeper tiff(filePath);
    ASSERT_TRUE(tiff.isValid());
    int dirIndex = 0;
    slideio::NDPITiffDirectory dir;
    slideio::NDPITiffTools::scanTiffDirTags(tiff.getHandle(), dirIndex, 0, dir);
    dir.dataType = slideio::DataType::DT_Byte;
    const std::vector<int> channelIndices = { 1 };
    cv::Mat stripRaster;
    cv::Rect roi = { dir.width / 3, dir.height / 3, 400, 300 };
    slideio::NDPITiffTools::readJpegDirectoryRegion(tiff.getHandle(), filePath, roi, dir, channelIndices, stripRaster);
    EXPECT_EQ(roi.height, stripRaster.rows);
    EXPECT_EQ(roi.width, stripRaster.cols);
    EXPECT_EQ(1, stripRaster.channels());
    //slideio::NDPITestTools::writePNG(stripRaster, testFilePath);
    cv::Mat testRaster;
    TestTools::readPNG(testFilePath, testRaster);
    TestTools::compareRasters(testRaster, stripRaster);
    //showRaster(stripRaster);
}

TEST_F(NDPITiffToolsTests, readScanlinesDNLMarkerInversedChannels)
{
    std::string filePath = TestTools::getTestImagePath("hamamatsu", "HE_Hamamatsu.ndpi");
    SLIDEIO_SKIP_IF_IMAGE_MISSING(filePath);
    std::string testFilePath = TestTools::getTestImagePath("hamamatsu", "HE_Hamamatsu-roi-inversed.png");
    SLIDEIO_SKIP_IF_IMAGE_MISSING(testFilePath);
    slideio::NDPITIFFKeeper tiff(filePath);
    ASSERT_TRUE(tiff.isValid());
    int dirIndex = 0;
    slideio::NDPITiffDirectory dir;
    slideio::NDPITiffTools::scanTiffDirTags(tiff.getHandle(), dirIndex, 0, dir);
    dir.dataType = slideio::DataType::DT_Byte;
    const std::vector<int> channelIndices = { 2,0,1};
    cv::Mat stripRaster;
    cv::Rect roi = { dir.width / 2, dir.height / 2, 400, 300 };
    slideio::NDPITiffTools::readJpegDirectoryRegion(tiff.getHandle(), filePath, roi, dir, channelIndices, stripRaster);
    EXPECT_EQ(roi.height, stripRaster.rows);
    EXPECT_EQ(roi.width, stripRaster.cols);
    //slideio::NDPITestTools::writePNG(stripRaster, testFilePath);
    cv::Mat testRaster;
    TestTools::readPNG(testFilePath, testRaster);
    TestTools::compareRasters(testRaster, stripRaster);
    //showRaster(stripRaster);
}


TEST_F(NDPITiffToolsTests, readMCUTile)
{
    std::string filePath = TestTools::getTestImagePath("hamamatsu", "openslide/CMU-1.ndpi");
    SLIDEIO_SKIP_IF_IMAGE_MISSING(filePath);
    std::string testFilePath = TestTools::getTestImagePath("hamamatsu", "openslide/CMU-1-tile.png");
    SLIDEIO_SKIP_IF_IMAGE_MISSING(testFilePath);
    slideio::NDPIFile ndpi;
    ndpi.init(filePath);
    size_t dirCount = ndpi.directories().size();
    const slideio::NDPITiffDirectory& dir = ndpi.directories()[0];
    cv::Mat tileRaster;
    std::unique_ptr<FILE, slideio::Tools::FileDeleter> sfile(slideio::Tools::openFile(ndpi.getFilePath(), "rb"));
    FILE* file = sfile.get();
    slideio::NDPITiffTools::readMCUTile(file, dir, 87501, tileRaster);
    EXPECT_EQ(tileRaster.rows, dir.tileHeight);
    EXPECT_EQ(tileRaster.cols, dir.tileWidth);
    EXPECT_EQ(tileRaster.channels(), 3);
    cv::Mat testRaster;
    TestTools::readPNG(testFilePath, testRaster);
    cv::cvtColor(testRaster, testRaster, cv::COLOR_BGRA2BGR);
    TestTools::compareRasters(tileRaster, testRaster);
}


TEST_F(NDPITiffToolsTests, getDirectoryType) {

    slideio::NDPITiffDirectory dir;
    dir.width = 100;
    dir.height = 100;

    dir.tiled = true;
    EXPECT_EQ(dir.getType(), slideio::NDPITiffDirectory::Type::Tiled);

    dir.tiled = false;
    dir.tileWidth = 1;
    dir.tileHeight = 1;
    dir.mcuStarts.push_back(1);
    dir.slideioCompression = slideio::Compression::Jpeg;
    EXPECT_EQ(dir.getType(), slideio::NDPITiffDirectory::Type::SingleStripeMCU);

    dir.tiled = false;
    dir.tileWidth = 10;
    dir.tileHeight = 10;
    dir.rowsPerStrip = dir.height;
    dir.mcuStarts.push_back(1);
    dir.slideioCompression = slideio::Compression::Uncompressed;
    EXPECT_EQ(dir.getType(), slideio::NDPITiffDirectory::Type::SingleStripe);

    dir.tiled = false;
    dir.tileWidth = 10;
    dir.tileHeight = 10;
    dir.rowsPerStrip = dir.tileHeight;
    dir.mcuStarts.push_back(1);
    dir.slideioCompression = slideio::Compression::Uncompressed;
    EXPECT_EQ(dir.getType(), slideio::NDPITiffDirectory::Type::Striped);

    dir.tileWidth = 0;
    dir.tileHeight = 0;
    dir.mcuStarts.clear();
    dir.rowsPerStrip = dir.height;
    EXPECT_EQ(dir.getType(), slideio::NDPITiffDirectory::Type::SingleStripe);

    dir.rowsPerStrip = 0;
    EXPECT_EQ(dir.getType(), slideio::NDPITiffDirectory::Type::Striped);
}

// Observed against the unmodified function, which called libtiff::TIFFClose
// unconditionally: this aborted the test process with an access violation
// (SEH 0xc0000005). slideio::TiffTools::closeTiffFile has always guarded the null case;
// the NDPI twin did not, and NDPIFile's destructor called it directly.
TEST_F(NDPITiffToolsTests, closeTiffFileIgnoresANullHandle)
{
    slideio::NDPITiffTools::closeTiffFile(nullptr);
    SUCCEED() << "closing nothing is not an error";
}

// No NDPI image in the corpus available to this task carries an ICC tag (checked with
// a raw TIFF IFD walker over the whole hamamatsu corpus). This proves the read side of
// the wiring directly against NDPITiffTools::scanTiffDirTags -- the exact function this
// task modifies -- rather than only against files that happen to lack the tag: a real
// embedded sRGB profile is written into a synthetic TIFF (see synthetic_tiff.hpp for why
// it is hand-built rather than written with a libtiff API), then scanned back through
// the ndpi driver's own reader.
TEST_F(NDPITiffToolsTests, scanTiffDirTagsReadsTheIccProfile)
{
    const slideio::ColorProfile injected = slideio::IccTransform::createSRGBProfile();
    ASSERT_FALSE(injected.isEmpty());
    const std::vector<uint8_t>& profileBytes = injected.getData();

    slideio::TempFile tempTiff("ndpi");
    const std::string tempPath = tempTiff.getPath().string();
    slideio_test::writeSyntheticIccTiff(tempPath, profileBytes);

    libtiff::TIFF* ndpiTiff = slideio::NDPITiffTools::openTiffFile(tempPath);
    ASSERT_TRUE(ndpiTiff != nullptr);
    slideio::NDPITiffDirectory dir;
    slideio::NDPITiffTools::scanTiffDirTags(ndpiTiff, 0, 0, dir);
    slideio::NDPITiffTools::closeTiffFile(ndpiTiff);

    ASSERT_EQ(profileBytes, dir.iccProfile);
}

// The else branch that clears iccProfile when the tag is absent matters because
// scanTiffDirTags is called repeatedly against one NDPITiffDirectory instance on some
// paths (e.g. NDPIFile::scanFile reuses none per-instance today, but the directory
// struct itself is a plain value type callers may rescan into); without the clear, a
// directory lacking the tag would keep reporting a previous directory's profile.
TEST_F(NDPITiffToolsTests, scanTiffDirTagsClearsTheProfileWhenTheTagIsAbsent)
{
    const slideio::ColorProfile injected = slideio::IccTransform::createSRGBProfile();
    ASSERT_FALSE(injected.isEmpty());

    slideio::TempFile tempTiffWithIcc("ndpi");
    slideio_test::writeSyntheticIccTiff(tempTiffWithIcc.getPath().string(), injected.getData());

    slideio::TempFile tempTiffWithoutIcc("ndpi");
    slideio_test::writeSyntheticIccTiff(tempTiffWithoutIcc.getPath().string(), {});

    // Scan the tagged file first, populating dir.iccProfile ...
    libtiff::TIFF* taggedTiff = slideio::NDPITiffTools::openTiffFile(tempTiffWithIcc.getPath().string());
    ASSERT_TRUE(taggedTiff != nullptr);
    slideio::NDPITiffDirectory dir;
    slideio::NDPITiffTools::scanTiffDirTags(taggedTiff, 0, 0, dir);
    slideio::NDPITiffTools::closeTiffFile(taggedTiff);
    ASSERT_FALSE(dir.iccProfile.empty());

    // ... then rescan the SAME instance against a file with no tag: the stale profile
    // must not survive.
    libtiff::TIFF* untaggedTiff = slideio::NDPITiffTools::openTiffFile(tempTiffWithoutIcc.getPath().string());
    ASSERT_TRUE(untaggedTiff != nullptr);
    slideio::NDPITiffTools::scanTiffDirTags(untaggedTiff, 0, 0, dir);
    slideio::NDPITiffTools::closeTiffFile(untaggedTiff);

    EXPECT_TRUE(dir.iccProfile.empty());
}

TEST(NDPITiffTools, tiffDateTimeToEpochSeconds)
{
    // TIFF spells DateTime (306) "YYYY:MM:DD HH:MM:SS", colons in the date and
    // a space before the time -- neither of which ISO 8601 accepts.
    ASSERT_TRUE(slideio::NDPITiffTools::tiffDateTimeToEpochSeconds("2009:12:31 09:11:46").has_value());
    EXPECT_EQ(*slideio::NDPITiffTools::tiffDateTimeToEpochSeconds("2009:12:31 09:11:46"), 1262250706LL);
    EXPECT_EQ(*slideio::NDPITiffTools::tiffDateTimeToEpochSeconds("2017:02:27 15:29:26"), 1488209366LL);
    EXPECT_EQ(*slideio::NDPITiffTools::tiffDateTimeToEpochSeconds("2014:04:30 14:51:30"), 1398869490LL);
}

TEST(NDPITiffTools, tiffDateTimeToEpochSecondsRejectsWhatItCannotRead)
{
    EXPECT_FALSE(slideio::NDPITiffTools::tiffDateTimeToEpochSeconds("").has_value());
    EXPECT_FALSE(slideio::NDPITiffTools::tiffDateTimeToEpochSeconds("2009:12:31").has_value());
    EXPECT_FALSE(slideio::NDPITiffTools::tiffDateTimeToEpochSeconds("yesterday").has_value());
    EXPECT_FALSE(slideio::NDPITiffTools::tiffDateTimeToEpochSeconds("2009:13:31 09:11:46").has_value());
    EXPECT_FALSE(slideio::NDPITiffTools::tiffDateTimeToEpochSeconds("2009:12:32 09:11:46").has_value());
    EXPECT_FALSE(slideio::NDPITiffTools::tiffDateTimeToEpochSeconds("2009:12:31 25:11:46").has_value());
    // A blank DateTime is what a TIFF writer leaves behind when it has nothing
    // to say, and is not a date.
    EXPECT_FALSE(slideio::NDPITiffTools::tiffDateTimeToEpochSeconds("    :  :      :  :  ").has_value());
}

TEST_F(NDPITiffToolsTests, scanTiffDirTagsClearsTheDateTimeWhenTheTagIsAbsent)
{
    // NDPITiffDirectory is a plain value type callers may rescan into, so a
    // field left alone on a miss keeps the previous directory's value. A stale
    // DateTime would have NDPIScene report an acquisition time the second file
    // never stated. Same invariant as the ICC profile above.
    std::string filePath = TestTools::getTestImagePath("hamamatsu", "openslide/CMU-1.ndpi");
    SLIDEIO_SKIP_IF_IMAGE_MISSING(filePath);

    libtiff::TIFF* datedTiff = slideio::NDPITiffTools::openTiffFile(filePath);
    ASSERT_TRUE(datedTiff != nullptr);
    slideio::NDPITiffDirectory dir;
    slideio::NDPITiffTools::scanTiffDirTags(datedTiff, 0, 0, dir);
    slideio::NDPITiffTools::closeTiffFile(datedTiff);
    ASSERT_FALSE(dir.dateTime.empty());

    slideio::TempFile tempTiff("ndpi");
    slideio_test::writeSyntheticIccTiff(tempTiff.getPath().string(), {});
    libtiff::TIFF* undatedTiff = slideio::NDPITiffTools::openTiffFile(tempTiff.getPath().string());
    ASSERT_TRUE(undatedTiff != nullptr);
    slideio::NDPITiffTools::scanTiffDirTags(undatedTiff, 0, 0, dir);
    slideio::NDPITiffTools::closeTiffFile(undatedTiff);
    EXPECT_TRUE(dir.dateTime.empty()) << "stale DateTime survived: " << dir.dateTime;
}

namespace
{
    // One 64 x 64 8-bit page, written with the NDPI libtiff fork, carrying
    // XResolution and YResolution, and the given ResolutionUnit when it is
    // non-zero; 0 leaves the tag out of the file.
    void writeTiffWithResolution(const std::string& path, float resolution, uint16_t resolutionUnit)
    {
        libtiff::TIFF* tiff = libtiff::TIFFOpen(path.c_str(), "w");
        ASSERT_TRUE(tiff != nullptr) << "Failed to create temporary TIFF file";
        libtiff::TIFFSetField(tiff, TIFFTAG_IMAGEWIDTH, 64U);
        libtiff::TIFFSetField(tiff, TIFFTAG_IMAGELENGTH, 64U);
        libtiff::TIFFSetField(tiff, TIFFTAG_BITSPERSAMPLE, 8U);
        libtiff::TIFFSetField(tiff, TIFFTAG_SAMPLESPERPIXEL, 1U);
        libtiff::TIFFSetField(tiff, TIFFTAG_PLANARCONFIG, PLANARCONFIG_CONTIG);
        libtiff::TIFFSetField(tiff, TIFFTAG_PHOTOMETRIC, PHOTOMETRIC_MINISBLACK);
        libtiff::TIFFSetField(tiff, TIFFTAG_ROWSPERSTRIP, 64U);
        libtiff::TIFFSetField(tiff, TIFFTAG_XRESOLUTION, resolution);
        libtiff::TIFFSetField(tiff, TIFFTAG_YRESOLUTION, resolution);
        if (resolutionUnit != 0) {
            libtiff::TIFFSetField(tiff, TIFFTAG_RESOLUTIONUNIT, resolutionUnit);
        }
        std::vector<uint8_t> stripData(64 * 64, 0);
        libtiff::TIFFWriteEncodedStrip(tiff, 0, stripData.data(), (int)stripData.size());
        libtiff::TIFFClose(tiff);
    }

    slideio::Resolution scanResolution(const std::string& path)
    {
        libtiff::TIFF* tiff = slideio::NDPITiffTools::openTiffFile(path);
        if (tiff == nullptr) {
            throw std::runtime_error("Failed to open temporary TIFF file");
        }
        slideio::NDPITiffDirectory dir;
        slideio::NDPITiffTools::scanTiffDirTags(tiff, 0, 0, dir);
        slideio::NDPITiffTools::closeTiffFile(tiff);
        return dir.res;
    }
}

// The NDPI driver keeps its own copy of the directory scan, so the three
// resolution cases TiffTools gets right have to be checked here too.
TEST(NDPITiffTools, resolutionInInchesIsConverted)
{
    slideio::TempFile tempTiff("tif");
    writeTiffWithResolution(tempTiff.getPath().string(), 25400.f, RESUNIT_INCH);
    const slideio::Resolution res = scanResolution(tempTiff.getPath().string());
    EXPECT_DOUBLE_EQ(res.x, 1e-6);
    EXPECT_DOUBLE_EQ(res.y, 1e-6);
}

// TIFF 6.0 defines the default ResolutionUnit as the inch.
TEST(NDPITiffTools, resolutionWithoutUnitTagIsInDotsPerInch)
{
    slideio::TempFile tempTiff("tif");
    writeTiffWithResolution(tempTiff.getPath().string(), 40000.f, 0);
    const slideio::Resolution res = scanResolution(tempTiff.getPath().string());
    EXPECT_DOUBLE_EQ(res.x, 0.0254 / 40000.);
    EXPECT_DOUBLE_EQ(res.y, 0.0254 / 40000.);
}

// A ResolutionUnit of 1 says the numbers have no absolute unit: the size of a
// pixel is unknown, and the raw XResolution is not a length.
TEST(NDPITiffTools, resolutionUnitNoneGivesUnknownResolution)
{
    slideio::TempFile tempTiff("tif");
    writeTiffWithResolution(tempTiff.getPath().string(), 2270.f, RESUNIT_NONE);
    const slideio::Resolution res = scanResolution(tempTiff.getPath().string());
    EXPECT_DOUBLE_EQ(res.x, 0.);
    EXPECT_DOUBLE_EQ(res.y, 0.);
}
