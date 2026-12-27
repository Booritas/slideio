#include <gtest/gtest.h>
//#include <opencv2/highgui.hpp>

#include "slideio/imagetools/tifftools.hpp"
#include "tests/testlib/testtools.hpp"
#include "slideio/imagetools/imagetools.hpp"
#include "opencv2/imgproc.hpp"
#include "slideio/imagetools/tiffkeeper.hpp"
#include "slideio/slideio/imagedrivermanager.hpp"
#include "slideio/slideio/slide.hpp"
#include "slideio/slideio/slideio.hpp"
#include "slideio/imagetools/icctransform.hpp"
#include "slideio/core/tools/tempfile.hpp"
#include "slideio/imagetools/libtiff.hpp"
#include "slideio/imagetools/encodeparameters.hpp"

class TiffToolsTests : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        slideio::ImageDriverManager::setLogLevel("ERROR");
    }
    static void TearDownTestSuite() {
    }
};


TEST_F(TiffToolsTests, scanTiffFile)
{
    std::string filePath = TestTools::getTestImagePath("svs","JP2K-33003-1.svs");
    SLIDEIO_SKIP_IF_IMAGE_MISSING(filePath);
    std::vector<slideio::TiffDirectory> dirs;
    slideio::TiffTools::scanFile(filePath, dirs);
    int dirCount = (int)dirs.size();
    ASSERT_EQ(dirCount, 6);
    const slideio::TiffDirectory& dir = dirs[0];
    EXPECT_EQ(dir.width, 15374);
    EXPECT_EQ(dir.height, 17497);
    EXPECT_TRUE(dir.tiled);
    EXPECT_EQ(dir.tileWidth, 256);
    EXPECT_EQ(dir.tileHeight, 256);
    EXPECT_EQ(dir.channels, 3);
    EXPECT_EQ(dir.bitsPerSample, 8);
    EXPECT_EQ(dir.description.size(),530);
    const slideio::TiffDirectory& dir5 = dirs[5];
    EXPECT_EQ(dir5.width, 1280);
    EXPECT_EQ(dir5.height, 421);
    EXPECT_FALSE(dir5.tiled);
    EXPECT_EQ(dir5.tileWidth, 0);
    EXPECT_EQ(dir5.tileHeight, 0);
    EXPECT_EQ(dir5.channels, 3);
    EXPECT_EQ(dir5.bitsPerSample, 8);
    EXPECT_EQ(dir5.description.size(),44);
    EXPECT_TRUE(dir5.interleaved);
    EXPECT_EQ(0, dir5.res.x);
    EXPECT_EQ(0,dir5.res.y);
    EXPECT_EQ((uint32_t)7,dir5.compression);
}

TEST_F(TiffToolsTests, readStripedDir8bitInterleavedPhotometric2)
{
    std::string filePathTiff = TestTools::getTestImagePath("svs","CMU-1-Small-Region.svs");
    SLIDEIO_SKIP_IF_IMAGE_MISSING(filePathTiff);
    std::string filePathBmp = TestTools::getTestImagePath("svs", "CMU-1-Small-Region-page-2.bmp");
    SLIDEIO_SKIP_IF_IMAGE_MISSING(filePathBmp);
    libtiff::TIFF* tiff = slideio::TiffTools::openTiffFile(filePathTiff);;
    ASSERT_TRUE(tiff!=nullptr);
    int dirIndex = 2;
    slideio::TiffDirectory dir;
    slideio::TiffTools::scanTiffDirTags(tiff, dirIndex, 0, dir);
    dir.dataType = slideio::DataType::DT_Byte;
    cv::Mat dirRaster;
    slideio::TiffTools::readStripedDir(tiff, dir, dirRaster);
    slideio::TiffTools::closeTiffFile(tiff);
    cv::Mat image;
    slideio::ImageTools::readBitmap(filePathBmp, image);
	double sim = slideio::ImageTools::computeSimilarity(dirRaster, image);
	ASSERT_LT(0.99, sim);
}

TEST_F(TiffToolsTests, readStripedDir16bitSingleChannel)
{
    std::string filePathTiff = TestTools::getTestImagePath("gdal", "img_2448x2448_1x16bit_SRC_RGB_ducks.tif");
    SLIDEIO_SKIP_IF_IMAGE_MISSING(filePathTiff);
    std::string filePathRaw = TestTools::getTestImagePath("gdal", "img_2448x2448_1x16bit_SRC_RGB_ducks.raw");
    SLIDEIO_SKIP_IF_IMAGE_MISSING(filePathRaw);
    libtiff::TIFF* tiff = slideio::TiffTools::openTiffFile(filePathTiff);;
    ASSERT_TRUE(tiff != nullptr);
    int dirIndex = 0;
    slideio::TiffDirectory dir;
    slideio::TiffTools::scanTiffDirTags(tiff, dirIndex, 0, dir);
    cv::Mat dirRaster;
    slideio::TiffTools::readStripedDir(tiff, dir, dirRaster);
    slideio::TiffTools::closeTiffFile(tiff);
    cv::Mat rawRaster(dirRaster.rows, dirRaster.cols, dirRaster.type());
    TestTools::readRawImage(filePathRaw, rawRaster);
    double sim = slideio::ImageTools::computeSimilarity(dirRaster, rawRaster);
    ASSERT_LT(0.99, sim);
}

TEST_F(TiffToolsTests, readStripedDir16bitSingleChannel2ndDir)
{
    std::string filePathTiff = TestTools::getTestImagePath("gdal", "multipage-ducks.tif");
    SLIDEIO_SKIP_IF_IMAGE_MISSING(filePathTiff);
    std::string filePathRaw = TestTools::getTestImagePath("gdal", "img_2448x2448_1x16bit_SRC_RGB_ducks.raw");
    SLIDEIO_SKIP_IF_IMAGE_MISSING(filePathRaw);
    libtiff::TIFF* tiff = slideio::TiffTools::openTiffFile(filePathTiff);;
    ASSERT_TRUE(tiff != nullptr);
    int dirIndex = 1;
    slideio::TiffDirectory dir;
    slideio::TiffTools::scanTiffDirTags(tiff, dirIndex, 0, dir);
    cv::Mat dirRaster;
    slideio::TiffTools::readStripedDir(tiff, dir, dirRaster);
    slideio::TiffTools::closeTiffFile(tiff);
    cv::Mat rawRaster(dirRaster.rows, dirRaster.cols, dirRaster.type());
    TestTools::readRawImage(filePathRaw, rawRaster);
    double sim = slideio::ImageTools::computeSimilarity(dirRaster, rawRaster);
    ASSERT_LT(0.99, sim);
}

TEST_F(TiffToolsTests, readStripedDir16bit3Channels)
{
    std::string filePathTiff = TestTools::getTestImagePath("gdal", "img_2448x2448_3x16bit_SRC_RGB_ducks.tif");
    SLIDEIO_SKIP_IF_IMAGE_MISSING(filePathTiff);
    std::string filePathRaw = TestTools::getTestImagePath("gdal", "img_2448x2448_3x16bit_SRC_RGB_ducks.raw");
    SLIDEIO_SKIP_IF_IMAGE_MISSING(filePathRaw);
    libtiff::TIFF* tiff = slideio::TiffTools::openTiffFile(filePathTiff);;
    ASSERT_TRUE(tiff != nullptr);
    int dirIndex = 0;
    slideio::TiffDirectory dir;
    slideio::TiffTools::scanTiffDirTags(tiff, dirIndex, 0, dir);
    cv::Mat dirRaster;
    slideio::TiffTools::readStripedDir(tiff, dir, dirRaster);
    slideio::TiffTools::closeTiffFile(tiff);
    cv::Mat rawRaster(dirRaster.rows, dirRaster.cols, dirRaster.type());
    TestTools::readRawImage(filePathRaw, rawRaster);
    double sim = slideio::ImageTools::computeSimilarity(dirRaster, rawRaster);
    ASSERT_LT(0.99, sim);
}

TEST_F(TiffToolsTests, readTile_jpeg)
{
    const std::string filePath = 
        TestTools::getTestImagePath("svs","CMU-1-Small-Region.svs");
    const std::string tilePath = 
        TestTools::getTestImagePath("svs","CMU-1-Small-Region-page-0-tile_5-5.bmp");
    // read tile from a tiff file
    libtiff::TIFF* tiff = slideio::TiffTools::openTiffFile(filePath);
    ASSERT_TRUE(tiff!=nullptr);
    slideio::TiffDirectory dir;
    slideio::TiffTools::scanTiffDir(tiff, 0, 0, dir);
    dir.dataType = slideio::DataType::DT_Byte;
    int tile_sx = (dir.width-1)/dir.tileWidth + 1;
    int tile = 5*tile_sx + 5;
    std::vector<int> channelIndices = {0};
    cv::Mat tileRaster;
    slideio::TiffTools::readTile(tiff, dir, tile, channelIndices, tileRaster);
    slideio::TiffTools::closeTiffFile(tiff);
    // read extracted tile
    cv::Mat bmpRaster;
    slideio::ImageTools::readSmallImageRaster(tilePath, bmpRaster);
    cv::Mat bmpChannel;
    cv::extractChannel(bmpRaster, bmpChannel, 0);
    // compare similarity of rasters from bmp and decoded jp2k file
    auto dataSize = bmpChannel.total() * bmpChannel.elemSize();
    bool equal = std::equal(tileRaster.data, tileRaster.data + dataSize, bmpChannel.data);
    ASSERT_TRUE(equal);
}

TEST_F(TiffToolsTests, readTile_J2K)
{
    const std::string filePath = 
        TestTools::getTestImagePath("svs","CMU-1-Small-Region.svs");
    const std::string bmpPath = 
        TestTools::getTestImagePath("svs","CMU-1-Small-Region-page-0-tile_5-5.bmp");
    // read tile from a tiff file
    libtiff::TIFF* tiff = slideio::TiffTools::openTiffFile(filePath);
    ASSERT_TRUE(tiff!=nullptr);
    slideio::TiffDirectory dir;
    slideio::TiffTools::scanTiffDir(tiff, 0,0,dir);
    dir.dataType = slideio::DataType::DT_Byte;
    int tile_sx = (dir.width-1)/dir.tileWidth + 1;
    int tile = 5*tile_sx + 5;
    cv::Mat tileRaster;
    std::vector<int> channelIndices;
    slideio::TiffTools::readTile(tiff, dir, tile, channelIndices, tileRaster);
    slideio::TiffTools::closeTiffFile(tiff);
    cv::Mat bmpRaster;
    slideio::ImageTools::readSmallImageRaster(bmpPath, bmpRaster);
    // compare similarity of rasters from bmp and decoded jp2k file
    cv::Mat score;
    cv::matchTemplate(tileRaster, bmpRaster, score, cv::TM_CCOEFF_NORMED);
    double minScore(0), maxScore(0);
    cv::minMaxLoc(score, &minScore, &maxScore);
    ASSERT_LT(0.99, minScore);
}

TEST_F(TiffToolsTests, readTile_jpeg_swapChannles)
{
    const std::string filePath =
        TestTools::getTestImagePath("svs", "CMU-1-Small-Region.svs");
    const std::string tilePath =
        TestTools::getTestImagePath("svs", "CMU-1-Small-Region-page-0-tile_5-5.bmp");
    // read tile from a tiff file
    libtiff::TIFF* tiff = slideio::TiffTools::openTiffFile(filePath);
    ASSERT_TRUE(tiff != nullptr);
    slideio::TiffDirectory dir;
    slideio::TiffTools::scanTiffDir(tiff, 0, 0, dir);
    dir.dataType = slideio::DataType::DT_Byte;
    int tile_sx = (dir.width - 1) / dir.tileWidth + 1;
    int tile = 5 * tile_sx + 5;
    std::vector<int> channelIndices = { 2, 1, 0 };
    cv::Mat tileRaster;
    slideio::TiffTools::readTile(tiff, dir, tile, channelIndices, tileRaster);
    slideio::TiffTools::closeTiffFile(tiff);
    // read extracted tile
    cv::Mat bmpRaster;
    slideio::ImageTools::readSmallImageRaster(tilePath, bmpRaster);
    ASSERT_EQ(bmpRaster.cols, tileRaster.cols);
    ASSERT_EQ(bmpRaster.rows, tileRaster.rows);
    ASSERT_EQ(bmpRaster.channels(), tileRaster.channels());

    int channelSize = bmpRaster.cols * bmpRaster.rows;

    for (int swapedIndex = 0; swapedIndex < 3; ++swapedIndex)
    {
        int originIndex = channelIndices[swapedIndex];
        cv::Mat originChannel, swapedChannel;
        cv::extractChannel(bmpRaster, originChannel, originIndex);
        cv::extractChannel(tileRaster, swapedChannel, swapedIndex);
        EXPECT_EQ(std::memcmp(originChannel.data, swapedChannel.data, channelSize), 0);
    }
}

TEST_F(TiffToolsTests, readPhotometricYCbCr)
{
    std::string filePath = TestTools::getTestImagePath("scn", "Leica-Fluorescence-1.scn");
    SLIDEIO_SKIP_IF_IMAGE_MISSING(filePath);
    std::vector<slideio::TiffDirectory> dirs;
    slideio::TiffTools::scanFile(filePath, dirs);
    int dirCount = (int)dirs.size();
    ASSERT_EQ(dirCount, 18);
    const slideio::TiffDirectory& dir = dirs[0];
    EXPECT_EQ(dir.photometric, 6);
    EXPECT_EQ(dir.YCbCrSubsampling[0], 2);
    EXPECT_EQ(dir.YCbCrSubsampling[1], 2);
    const slideio::TiffDirectory& dir2 = dirs[6];
    EXPECT_EQ(dir2.photometric, 1);
    EXPECT_EQ(dir2.YCbCrSubsampling[0], 2);
    EXPECT_EQ(dir2.YCbCrSubsampling[1], 2);
}

TEST_F(TiffToolsTests, readNotRGBTile)
{
    std::string filePath = TestTools::getTestImagePath("scn", "Leica-Fluorescence-1.scn");
    SLIDEIO_SKIP_IF_IMAGE_MISSING(filePath);
    std::vector<slideio::TiffDirectory> dirs;
    slideio::TiffTools::scanFile(filePath, dirs);
    int dirCount = (int)dirs.size();
    ASSERT_EQ(dirCount, 18);
    const slideio::TiffDirectory& dir = dirs[0];
    slideio::TIFFKeeper tiff(slideio::TiffTools::openTiffFile(filePath));

    std::string tilePath = TestTools::getTestImagePath("scn", "Leica-Fluorescence-1/tile.png");
    SLIDEIO_SKIP_IF_IMAGE_MISSING(tilePath);
    cv::Mat tile;
    slideio::ImageTools::readSmallImageRaster(tilePath, tile);

    {
        cv::Mat raster;
        std::vector<int> channels = { 0,1,2 };
        slideio::TiffTools::readNotRGBTile(tiff.getHandle(), dir, 24, channels, raster);
        ASSERT_EQ(raster.cols, 512);
        ASSERT_EQ(raster.rows, 512);
        ASSERT_EQ(raster.channels(), 3);
        const int compare = std::memcmp(raster.data, tile.data, raster.total() * raster.elemSize());
        EXPECT_EQ(0, compare);
    }

    {
        cv::Mat raster;
        std::vector<int> channels = {};
        slideio::TiffTools::readNotRGBTile(tiff.getHandle(), dir, 24, channels, raster);
        ASSERT_EQ(raster.cols, 512);
        ASSERT_EQ(raster.rows, 512);
        ASSERT_EQ(raster.channels(), 3);
        const int compare = std::memcmp(raster.data, tile.data, raster.total() * raster.elemSize());
        EXPECT_EQ(0, compare);
    }

    {
        const int channelIndex = 1;
        cv::Mat tileChannel;
        cv::extractChannel(tile, tileChannel, channelIndex);
        cv::Mat raster;
        std::vector<int> channels = { channelIndex };
        slideio::TiffTools::readNotRGBTile(tiff.getHandle(), dir, 24, channels, raster);
        ASSERT_EQ(raster.cols, 512);
        ASSERT_EQ(raster.rows, 512);
        ASSERT_EQ(raster.channels(), 1);
        const int compare = std::memcmp(raster.data, tileChannel.data, raster.total() * raster.elemSize());
        EXPECT_EQ(0, compare);
    }
}

TEST_F(TiffToolsTests, openFileUtf8)
{
    std::string filePath = TestTools::getTestImagePath("gdal", u8"тест/тест.tif");
    SLIDEIO_SKIP_IF_IMAGE_MISSING(filePath);
    std::vector<slideio::TiffDirectory> dirs;
    slideio::TiffTools::scanFile(filePath, dirs);
    int dirCount = (int)dirs.size();
    ASSERT_EQ(dirCount, 1);
}


TEST_F(TiffToolsTests, iccProfileIsEmptyWhenTheTagIsAbsent)
{
    // Most TIFF-family slides carry no ICC tag; the field must stay empty
    // rather than holding stale bytes from a previous directory.
    std::string path = TestTools::getTestImagePath("svs", "CMU-1-Small-Region.svs");
    SLIDEIO_SKIP_IF_IMAGE_MISSING(path);
    std::vector<slideio::TiffDirectory> directories;
    slideio::TiffTools::scanFile(path, directories);
    ASSERT_FALSE(directories.empty());
    for (const auto& directory : directories) {
        ASSERT_TRUE(directory.iccProfile.empty());
    }
}

TEST(TiffTools, iccProfileIsPopulatedWhenTheTagIsPresent)
{
    // Create a temporary TIFF with an ICC profile, scan it back, and verify
    // the bytes match exactly. This tests the populate path (the if branch).
    slideio::ColorProfile profile = slideio::IccTransform::createSRGBProfile();
    const std::vector<uint8_t>& profileBytes = profile.getData();
    ASSERT_FALSE(profileBytes.empty()) << "sRGB profile is empty";

    // Create a temporary TIFF file with a single directory
    slideio::TempFile tempTiff("tiff");
    std::string tempPath = tempTiff.getPath().string();

    {
        libtiff::TIFF* tiff = slideio::TiffTools::openTiffFile(tempPath, false);
        ASSERT_TRUE(tiff != nullptr) << "Failed to create temporary TIFF file";

        // Write minimal required tags
        libtiff::TIFFSetField(tiff, TIFFTAG_IMAGEWIDTH, 256U);
        libtiff::TIFFSetField(tiff, TIFFTAG_IMAGELENGTH, 256U);
        libtiff::TIFFSetField(tiff, TIFFTAG_BITSPERSAMPLE, 8U);
        libtiff::TIFFSetField(tiff, TIFFTAG_SAMPLESPERPIXEL, 3U);
        libtiff::TIFFSetField(tiff, TIFFTAG_PLANARCONFIG, PLANARCONFIG_CONTIG);

        // Write the ICC profile tag
        libtiff::TIFFSetField(tiff, TIFFTAG_ICCPROFILE, (uint32_t)profileBytes.size(), profileBytes.data());

        // Write a minimal strip (not strictly required for ICC tag test, but keeps the TIFF valid)
        std::vector<uint8_t> stripData(256 * 3, 0);
        libtiff::TIFFWriteEncodedStrip(tiff, 0, stripData.data(), (int)stripData.size());

        slideio::TiffTools::closeTiffFile(tiff);
    }

    // Scan the file back
    std::vector<slideio::TiffDirectory> directories;
    slideio::TiffTools::scanFile(tempPath, directories);

    ASSERT_FALSE(directories.empty()) << "No directories found in temp TIFF";
    ASSERT_EQ(directories[0].iccProfile.size(), profileBytes.size())
        << "ICC profile size mismatch";
    ASSERT_EQ(directories[0].iccProfile, profileBytes)
        << "ICC profile bytes do not match (byte-for-byte comparison)";
}

TEST(TiffTools, iccProfileIsClearedOnReuse)
{
    // Create a temporary TIFF with an ICC profile
    slideio::ColorProfile profile = slideio::IccTransform::createSRGBProfile();
    const std::vector<uint8_t>& profileBytes = profile.getData();
    ASSERT_FALSE(profileBytes.empty());

    slideio::TempFile tempTiff("tiff");
    std::string tempPath = tempTiff.getPath().string();

    {
        libtiff::TIFF* tiff = slideio::TiffTools::openTiffFile(tempPath, false);
        ASSERT_TRUE(tiff != nullptr);

        // First directory with ICC profile
        libtiff::TIFFSetField(tiff, TIFFTAG_IMAGEWIDTH, 256U);
        libtiff::TIFFSetField(tiff, TIFFTAG_IMAGELENGTH, 256U);
        libtiff::TIFFSetField(tiff, TIFFTAG_BITSPERSAMPLE, 8U);
        libtiff::TIFFSetField(tiff, TIFFTAG_SAMPLESPERPIXEL, 3U);
        libtiff::TIFFSetField(tiff, TIFFTAG_PLANARCONFIG, PLANARCONFIG_CONTIG);
        libtiff::TIFFSetField(tiff, TIFFTAG_ICCPROFILE, (uint32_t)profileBytes.size(), profileBytes.data());

        std::vector<uint8_t> stripData(256 * 3, 0);
        libtiff::TIFFWriteEncodedStrip(tiff, 0, stripData.data(), (int)stripData.size());

        // Second directory WITHOUT ICC profile
        libtiff::TIFFWriteDirectory(tiff);
        libtiff::TIFFSetField(tiff, TIFFTAG_IMAGEWIDTH, 128U);
        libtiff::TIFFSetField(tiff, TIFFTAG_IMAGELENGTH, 128U);
        libtiff::TIFFSetField(tiff, TIFFTAG_BITSPERSAMPLE, 8U);
        libtiff::TIFFSetField(tiff, TIFFTAG_SAMPLESPERPIXEL, 3U);
        libtiff::TIFFSetField(tiff, TIFFTAG_PLANARCONFIG, PLANARCONFIG_CONTIG);
        // Intentionally do NOT set TIFFTAG_ICCPROFILE

        std::vector<uint8_t> stripData2(128 * 3, 0);
        libtiff::TIFFWriteEncodedStrip(tiff, 0, stripData2.data(), (int)stripData2.size());

        slideio::TiffTools::closeTiffFile(tiff);
    }

    // Scan once to populate iccProfile in first directory
    std::vector<slideio::TiffDirectory> directories;
    slideio::TiffTools::scanFile(tempPath, directories);

    ASSERT_EQ(directories.size(), 2) << "Expected 2 directories";
    ASSERT_EQ(directories[0].iccProfile, profileBytes)
        << "First directory should have ICC profile";

    // Now test the reuse scenario: reuse the first directory object and scan
    // the second directory into it
    slideio::TiffDirectory reuseDir;

    // Populate it with the first directory (which has a profile)
    libtiff::TIFF* tiff = slideio::TiffTools::openTiffFile(tempPath);
    slideio::TiffTools::scanTiffDirTags(tiff, 0, 0, reuseDir);
    ASSERT_FALSE(reuseDir.iccProfile.empty())
        << "First scan should have populated iccProfile";
    ASSERT_EQ(reuseDir.iccProfile, profileBytes);

    // Now scan the second directory (without ICC tag) into the SAME object
    slideio::TiffTools::scanTiffDirTags(tiff, 1, 0, reuseDir);

    slideio::TiffTools::closeTiffFile(tiff);

    // The field must be cleared because the second directory has no ICC tag
    ASSERT_TRUE(reuseDir.iccProfile.empty())
        << "iccProfile was not cleared when scanning a directory without ICC tag; "
        << "stale data from previous directory would be attributed to this one";
}

// Encoders pad edge tiles to the full tile size; one may pad the last JPEG 2000 strip to
// the full rows-per-strip the same way. Such a strip decodes taller than the rows it
// carries, and must be cropped rather than rejected. The file is written here: a 128x80
// image in two strips of 64 rows, the second of which is encoded at 64 rows although only
// 16 of them are inside the image. (Smaller strips are refused by the encoder's default
// number of resolutions.)
TEST_F(TiffToolsTests, readStripedDirCropsAPaddedJpeg2000Strip)
{
    const int width = 128;
    const int height = 80;
    const int rowsPerStrip = 64;
    cv::Mat stripRasters[2];
    for (int strip = 0; strip < 2; ++strip) {
        stripRasters[strip].create(rowsPerStrip, width, CV_8UC1);
        cv::randu(stripRasters[strip], cv::Scalar(0), cv::Scalar(255));
    }
    slideio::TempFile tempFile("tif");
    const std::string path = tempFile.getPath().string();
    {
        slideio::TIFFKeeper tiff(path, false);
        libtiff::TIFF* hFile = tiff.getHandle();
        libtiff::TIFFSetField(hFile, TIFFTAG_IMAGEWIDTH, width);
        libtiff::TIFFSetField(hFile, TIFFTAG_IMAGELENGTH, height);
        libtiff::TIFFSetField(hFile, TIFFTAG_BITSPERSAMPLE, 8);
        libtiff::TIFFSetField(hFile, TIFFTAG_SAMPLESPERPIXEL, 1);
        libtiff::TIFFSetField(hFile, TIFFTAG_PHOTOMETRIC, PHOTOMETRIC_MINISBLACK);
        libtiff::TIFFSetField(hFile, TIFFTAG_PLANARCONFIG, PLANARCONFIG_CONTIG);
        libtiff::TIFFSetField(hFile, TIFFTAG_ROWSPERSTRIP, rowsPerStrip);
        ASSERT_EQ(1, libtiff::TIFFSetField(hFile, TIFFTAG_COMPRESSION, 34712));
        std::vector<uint8_t> buffer(width * rowsPerStrip * 4 + 4096);
        for (int strip = 0; strip < 2; ++strip) {
            const int size = slideio::ImageTools::encodeJp2KStream(stripRasters[strip], buffer.data(),
                static_cast<int>(buffer.size()), slideio::JP2KEncodeParameters());
            ASSERT_GT(size, 0);
            ASSERT_EQ(size, libtiff::TIFFWriteRawStrip(hFile, strip, buffer.data(), size));
        }
        ASSERT_EQ(1, libtiff::TIFFWriteDirectory(hFile));
    }

    // What the strips decode to, independently of the striped reader: the first whole,
    // the second cut to the 16 rows that are inside the image.
    std::vector<uint8_t> encoded(width * rowsPerStrip * 4 + 4096);
    cv::Mat expected(height, width, CV_8UC1);
    for (int strip = 0; strip < 2; ++strip) {
        const int size = slideio::ImageTools::encodeJp2KStream(stripRasters[strip], encoded.data(),
            static_cast<int>(encoded.size()), slideio::JP2KEncodeParameters());
        cv::Mat decoded;
        slideio::ImageTools::decodeJp2KStream(encoded.data(), size, decoded);
        ASSERT_EQ(cv::Size(width, rowsPerStrip), decoded.size());
        const int rows = std::min(rowsPerStrip, height - strip * rowsPerStrip);
        decoded(cv::Rect(0, 0, width, rows)).copyTo(expected(cv::Rect(0, strip * rowsPerStrip, width, rows)));
    }

    slideio::TIFFKeeper tiff(path);
    slideio::TiffDirectory dir;
    slideio::TiffTools::scanTiffDir(tiff.getHandle(), 0, 0, dir);
    ASSERT_EQ(34712, dir.compression);
    cv::Mat raster;
    ASSERT_NO_THROW(slideio::TiffTools::readStripedDir(tiff.getHandle(), dir, raster));
    ASSERT_EQ(expected.size(), raster.size());
    ASSERT_EQ(expected.type(), raster.type());
    EXPECT_EQ(0, cv::norm(expected, raster, cv::NORM_INF));
}

namespace {
    // Writes a 16x16 tiled RGB TIFF; xml/depth are optional tags.
    void writeTinyTiled(const std::string& path, const std::string* xml, const uint32_t* depth)
    {
        libtiff::TIFF* tiff = slideio::TiffTools::openTiffFile(path, false);
        ASSERT_TRUE(tiff != nullptr);
        libtiff::TIFFSetField(tiff, TIFFTAG_IMAGEWIDTH, 16U);
        libtiff::TIFFSetField(tiff, TIFFTAG_IMAGELENGTH, 16U);
        libtiff::TIFFSetField(tiff, TIFFTAG_BITSPERSAMPLE, 8U);
        libtiff::TIFFSetField(tiff, TIFFTAG_SAMPLESPERPIXEL, 3U);
        libtiff::TIFFSetField(tiff, TIFFTAG_PLANARCONFIG, PLANARCONFIG_CONTIG);
        libtiff::TIFFSetField(tiff, TIFFTAG_PHOTOMETRIC, PHOTOMETRIC_RGB);
        libtiff::TIFFSetField(tiff, TIFFTAG_TILEWIDTH, 16U);
        libtiff::TIFFSetField(tiff, TIFFTAG_TILELENGTH, 16U);
        if (xml) {
            libtiff::TIFFSetField(tiff, TIFFTAG_XMLPACKET, (uint32_t)xml->size(), xml->data());
        }
        if (depth) {
            libtiff::TIFFSetField(tiff, TIFFTAG_IMAGEDEPTH, *depth);
        }
        std::vector<uint8_t> tile(16 * 16 * 3, 0);
        libtiff::TIFFWriteEncodedTile(tiff, 0, tile.data(), (int)tile.size());
        slideio::TiffTools::closeTiffFile(tiff);
    }

    std::string readXml(const std::string& path)
    {
        std::vector<slideio::TiffDirectory> dirs;
        slideio::TiffTools::scanFile(path, dirs);
        EXPECT_FALSE(dirs.empty());
        libtiff::TIFF* tiff = slideio::TiffTools::openTiffFile(path, true);
        std::string xml = slideio::TiffTools::readXmlPacket(tiff, dirs[0]);
        slideio::TiffTools::closeTiffFile(tiff);
        return xml;
    }

    uint32_t readDepth(const std::string& path)
    {
        std::vector<slideio::TiffDirectory> dirs;
        slideio::TiffTools::scanFile(path, dirs);
        EXPECT_FALSE(dirs.empty());
        libtiff::TIFF* tiff = slideio::TiffTools::openTiffFile(path, true);
        uint32_t depth = slideio::TiffTools::readImageDepth(tiff, dirs[0]);
        slideio::TiffTools::closeTiffFile(tiff);
        return depth;
    }
}

TEST(TiffTools, readXmlPacketTrimsNul)
{
    slideio::TempFile temp("tif");
    const std::string path = temp.getPath().string();
    const std::string xml("<a b=\"1\"/>\0\0\0", 13);
    writeTinyTiled(path, &xml, nullptr);
    EXPECT_EQ("<a b=\"1\"/>", readXml(path));
}

TEST(TiffTools, readXmlPacketAbsent)
{
    slideio::TempFile temp("tif");
    const std::string path = temp.getPath().string();
    writeTinyTiled(path, nullptr, nullptr);
    EXPECT_EQ("", readXml(path));
}

TEST(TiffTools, readImageDepth)
{
    const uint32_t three = 3;
    slideio::TempFile with("tif");
    writeTinyTiled(with.getPath().string(), nullptr, &three);
    EXPECT_EQ(3U, readDepth(with.getPath().string()));
    slideio::TempFile without("tif");
    writeTinyTiled(without.getPath().string(), nullptr, nullptr);
    EXPECT_EQ(1U, readDepth(without.getPath().string()));
}

namespace
{
    // One 64 x 64 8-bit page carrying XResolution and YResolution, and the given
    // ResolutionUnit when it is non-zero; 0 leaves the tag out of the file.
    void writeTiffWithResolution(const std::string& path, float resolution, uint16_t resolutionUnit)
    {
        libtiff::TIFF* tiff = slideio::TiffTools::openTiffFile(path, false);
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
        slideio::TiffTools::closeTiffFile(tiff);
    }

    slideio::Resolution scanResolution(const std::string& path)
    {
        std::vector<slideio::TiffDirectory> directories;
        slideio::TiffTools::scanFile(path, directories);
        if (directories.empty()) {
            throw std::runtime_error("No directories found in temp TIFF");
        }
        return directories[0].res;
    }
}

// TIFF 6.0 defines the default ResolutionUnit as the inch, so a file that
// states XResolution and YResolution but omits the unit tag is in dots per inch.
TEST(TiffTools, resolutionWithoutUnitTagIsInDotsPerInch)
{
    slideio::TempFile tempTiff("tiff");
    const std::string path = tempTiff.getPath().string();
    writeTiffWithResolution(path, 40000.f, 0);
    const slideio::Resolution res = scanResolution(path);
    EXPECT_DOUBLE_EQ(res.x, 0.0254 / 40000.);
    EXPECT_DOUBLE_EQ(res.y, 0.0254 / 40000.);
}

TEST(TiffTools, resolutionInInchesIsConverted)
{
    slideio::TempFile tempTiff("tiff");
    const std::string path = tempTiff.getPath().string();
    writeTiffWithResolution(path, 25400.f, RESUNIT_INCH);
    const slideio::Resolution res = scanResolution(path);
    EXPECT_DOUBLE_EQ(res.x, 1e-6);
    EXPECT_DOUBLE_EQ(res.y, 1e-6);
}

// A ResolutionUnit of 1 says the numbers have no absolute unit: the size of a
// pixel is unknown, and the raw XResolution is not a length.
TEST(TiffTools, resolutionUnitNoneGivesUnknownResolution)
{
    slideio::TempFile tempTiff("tiff");
    const std::string path = tempTiff.getPath().string();
    writeTiffWithResolution(path, 1.f, RESUNIT_NONE);
    const slideio::Resolution res = scanResolution(path);
    EXPECT_DOUBLE_EQ(res.x, 0.);
    EXPECT_DOUBLE_EQ(res.y, 0.);
}

TEST(TiffTools, missingSamplesPerPixelReadsAsOneChannel)
{
    // A greyscale TIFF written without the SamplesPerPixel tag (Pillow's default):
    // the TIFF specification's default is 1.
    const int width = 32, height = 16;
    slideio::TempFile tempFile("tif");
    const std::string path = tempFile.getPath().string();
    {
        slideio::TIFFKeeper tiff(path, false);
        libtiff::TIFF* hFile = tiff.getHandle();
        libtiff::TIFFSetField(hFile, TIFFTAG_IMAGEWIDTH, width);
        libtiff::TIFFSetField(hFile, TIFFTAG_IMAGELENGTH, height);
        libtiff::TIFFSetField(hFile, TIFFTAG_BITSPERSAMPLE, 8);
        libtiff::TIFFSetField(hFile, TIFFTAG_PHOTOMETRIC, PHOTOMETRIC_MINISBLACK);
        libtiff::TIFFSetField(hFile, TIFFTAG_PLANARCONFIG, PLANARCONFIG_CONTIG);
        libtiff::TIFFSetField(hFile, TIFFTAG_ROWSPERSTRIP, height);
        libtiff::TIFFSetField(hFile, TIFFTAG_COMPRESSION, COMPRESSION_NONE);
        std::vector<uint8_t> row(width);
        for (int y = 0; y < height; ++y) {
            std::fill(row.begin(), row.end(), static_cast<uint8_t>(y));
            ASSERT_EQ(1, libtiff::TIFFWriteScanline(hFile, row.data(), y, 0));
        }
        ASSERT_EQ(1, libtiff::TIFFWriteDirectory(hFile));
    }
    {
        slideio::TIFFKeeper check(path);
        uint16_t samples = 99;
        ASSERT_EQ(0, libtiff::TIFFGetField(check.getHandle(), TIFFTAG_SAMPLESPERPIXEL, &samples))
            << "the fixture must not carry the tag";
    }

    slideio::TIFFKeeper tiff(path);
    slideio::TiffDirectory dir;
    slideio::TiffTools::scanTiffDir(tiff.getHandle(), 0, 0, dir);
    EXPECT_EQ(1, dir.channels);
    EXPECT_EQ(width, dir.width);
    EXPECT_EQ(height, dir.height);
    cv::Mat raster;
    ASSERT_NO_THROW(slideio::TiffTools::readStripedDir(tiff.getHandle(), dir, raster));
    EXPECT_EQ(cv::Size(width, height), raster.size());
    EXPECT_EQ(CV_8UC1, raster.type());
    EXPECT_EQ(5, raster.at<uint8_t>(5, 0));

    std::shared_ptr<slideio::Slide> slide = slideio::openSlide(path, "");
    ASSERT_TRUE(slide);
    EXPECT_EQ(1, slide->getScene(0)->getNumChannels());
}
