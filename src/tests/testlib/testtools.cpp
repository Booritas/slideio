#include <gtest/gtest.h>
#include "testtools.hpp"


#include <atomic>
#include <cmath>
#include <cstring>
#include <codecvt>
#include <fstream>
#include <numeric>
#include <filesystem>
#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>
#include <opencv2/core/mat.hpp>
#include "slideio/core/exceptions.hpp"
#include "slideio/core/cvscene.hpp"
#include "slideio/core/cvslide.hpp"
#include "slideio/imagetools/tifftools.hpp"
#include "slideio/core/imagedriver.hpp"
#include "slideio/core/tools/tools.hpp"
#include "slideio/imagetools/tiffkeeper.hpp"
#include <png.h>
#include <random>
#include <thread>

#include "slideio/core/tools/cvtools.hpp"
#include "slideio/core/tools/endian.hpp"

// For isFileHeldOpen, which inspects this process's own descriptor table.
#if !defined(WIN32)
#include <sys/stat.h>
#include <unistd.h>
#endif

static const char* TEST_PATH_VARIABLE = "SLIDEIO_TEST_DATA_PATH";
static const char* PRIV_TEST_PATH_VARIABLE = "SLIDEIO_TEST_DATA_PRIV_PATH";
static const char* TEST_FULL_TEST_PATH_VARIABLE = "SLIDEIO_IMAGES_PATH";


inline bool littleEndian()
{
    const int value{ 0x01 };
    const void* address = static_cast<const void*>(&value);
    const unsigned char* least_significant_address = static_cast<const unsigned char*>(address);
    return (*least_significant_address == 0x01);
}

bool TestTools::isPrivateTestEnabled()
{
    const char* var = getenv(PRIV_TEST_PATH_VARIABLE);
    return var != nullptr;
}

bool TestTools::isFullTestEnabled()
{
    const char* var = getenv(TEST_FULL_TEST_PATH_VARIABLE);
    return var != nullptr;
}

std::string TestTools::getTestImageDirectory(bool priv)
{
    const char *varName = priv ? PRIV_TEST_PATH_VARIABLE : TEST_PATH_VARIABLE;
    const char* var = getenv(varName);
    if(var==nullptr) {
        RAISE_RUNTIME_ERROR << "Undefined environment variable: " << varName;
    }
    std::string testDirPath(var);
    return testDirPath;
}

std::string TestTools::getTestImagePath(const std::string& subfolder, const std::string& image)
{
    const char* varName = TEST_FULL_TEST_PATH_VARIABLE;
    const char* var = getenv(varName);
    if (var == nullptr) {
        RAISE_RUNTIME_ERROR << "Undefined environment variable: " << varName;
    }
    std::string imagePath(var);
    if (!subfolder.empty())
        imagePath += std::string("/") + subfolder;
    imagePath += std::string("/") + image;
    return std::filesystem::path(imagePath).lexically_normal().string();
}

// A test that asserts "the handle was closed" needs that closure to be observable.
// Trying to delete the file is not a portable way to observe it. It reports closure
// only on Windows, where libtiff opens without FILE_SHARE_DELETE, so a live handle
// blocks removal. On POSIX, unlink() of an open file always succeeds -- the directory
// entry goes at once and the inode survives until the last descriptor closes -- so a
// delete probe there both misreports every open handle as closed and destroys the very
// file it was asked about.
//
// POSIX therefore asks the descriptor table directly: does any open descriptor in this
// process refer to the same (device, inode) as `path`? Identity is by inode rather than
// by a remembered descriptor number, so a number that libtiff has closed and the OS has
// since recycled for an unrelated file cannot be mistaken for the original handle.
//
// Windows keeps the delete probe, the only one proven on that platform. Mind the
// asymmetry it brings: there, a false result CONSUMES the file, so each file tolerates
// exactly one "is it closed yet" question, and it must be asked last.
bool TestTools::skipsMissingImages()
{
    // Cached: the answer cannot change during a run, and this is consulted from
    // every image-backed test.
    static const bool skip = [] {
        const char* value = getenv("SLIDEIO_SKIP_MISSING_IMAGES");
        if (value == nullptr) {
            return false;
        }
        const std::string setting(value);
        return !setting.empty() && setting != "0";
    }();
    return skip;
}

bool TestTools::imageExists(const std::string& path)
{
    // Test paths are UTF-8, like every path the library takes. On Windows a
    // std::filesystem::path built from a narrow std::string is decoded in the
    // ANSI code page instead, so the bytes of a non-ASCII name turn into a
    // directory that does not exist and the test skips over a file that is
    // there -- every openFileUtf8 test, with SLIDEIO_SKIP_MISSING_IMAGES set.
    // u8path decodes as UTF-8 everywhere; the library's own opens go through
    // Tools::toWstring for the same reason.
    std::error_code error;
    return std::filesystem::exists(std::filesystem::u8path(path), error);
}

bool TestTools::imageDirExists(const std::string& subfolder)
{
    const char* var = getenv(TEST_FULL_TEST_PATH_VARIABLE);
    if (var == nullptr) {
        // Nothing to look in. Let the caller fail the ordinary way, with the
        // "Undefined environment variable" message getTestImagePath raises.
        return true;
    }
    std::string dir(var);
    if (!subfolder.empty()) {
        dir += std::string("/") + subfolder;
    }
    // u8string(), not string(): the latter re-encodes in the ANSI code page on
    // Windows and would undo what imageExists is careful to do.
    return imageExists(std::filesystem::u8path(dir).lexically_normal().u8string());
}

bool TestTools::isFileHeldOpen(const std::string& path)
{
#if defined(WIN32)
    std::error_code error;
    if (!std::filesystem::exists(path, error)) {
        return false;
    }
    return !std::filesystem::remove(path, error);
#else
    struct stat target = {};
    if (::stat(path.c_str(), &target) != 0) {
        return false;
    }
    const int descriptorLimit = ::getdtablesize();
    for (int descriptor = 0; descriptor < descriptorLimit; ++descriptor) {
        struct stat held = {};
        if (::fstat(descriptor, &held) == 0
            && held.st_dev == target.st_dev
            && held.st_ino == target.st_ino) {
            return true;
        }
    }
    return false;
#endif
}


void TestTools::readRawImage(const std::string& path, cv::Mat& image)
{
	std::filesystem::path filePath(path);
    if (!std::filesystem::exists(filePath)) {
		RAISE_RUNTIME_ERROR << "TestTools::readRawImage: File " << path << " does not exist";
    }
    std::ifstream is;
    is.open(path, std::ios::binary);
    is.seekg(0, std::ios::end);
    auto length = is.tellg();
    is.seekg(0, std::ios::beg);
    is.read((char*)image.data, image.total() * image.elemSize());
    is.close();
    const int cvType = image.type() & CV_MAT_DEPTH_MASK;
    const slideio::DataType dt = slideio::CVTools::fromOpencvType(cvType);
    slideio::Endian::fromLittleEndianToNative(dt, image.data, image.total() * image.elemSize());

}

void TestTools::writeRawImage(const std::string& path, const cv::Mat& image) {
    std::ofstream os;
    os.open(path, std::ios::binary);
    if (!os.is_open()) {
        RAISE_RUNTIME_ERROR << "File " << path << " could not be opened for writing";
    }
    
    const int cvType = image.type() & CV_MAT_DEPTH_MASK;
    const slideio::DataType dt = slideio::CVTools::fromOpencvType(cvType);
    const size_t dataSize = image.total() * image.elemSize();
    
    std::vector<uint8_t> buffer(dataSize);
    std::memcpy(buffer.data(), image.data, dataSize);
    //slideio::Endian::fromNativeToLittleEndian(dt, buffer.data(), dataSize);
    
    os.write(reinterpret_cast<const char*>(buffer.data()), dataSize);
    os.close();
}

void TestTools::compareRasters(cv::Mat& raster1, cv::Mat& raster2)
{
    cv::Mat diff = raster1 != raster2;
    // Equal if no elements disagree
    double minVal(1.), maxVal(1.);
    cv::minMaxLoc(diff, &minVal, &maxVal);
    EXPECT_EQ(minVal, 0);
    EXPECT_EQ(maxVal, 0);
}

bool TestTools::compareRastersEx(cv::Mat& raster1, cv::Mat& raster2)
{
    cv::Mat diff = raster1 != raster2;
    // Equal if no elements disagree
    double minVal(1.), maxVal(1.);
    cv::minMaxLoc(diff, &minVal, &maxVal);
    return minVal < 1.e-6 && maxVal < 1.e-6;
}

bool TestTools::isRasterEmpty(cv::Mat& raster) {
    double minVal(1.), maxVal(1.);
    cv::minMaxLoc(raster, &minVal, &maxVal);
    return std::fabs(minVal) < 1.e-6 && std::fabs(maxVal) < 1.e-6;
}


#if defined(_DEBUG) && defined(_WIN32)
#include <opencv2/highgui.hpp>
#endif

void TestTools::showRaster(cv::Mat& raster)
{
#if defined(_DEBUG) && defined(_WIN32)
    cv::namedWindow("Display window", cv::WINDOW_AUTOSIZE);
    cv::imshow("Display window", raster);
    cv::waitKey(0);
#endif
}

void TestTools::showResampledRaster(cv::Mat& raster, int maxSize) {
#if defined(_DEBUG) && defined(_WIN32)
    if (raster.empty() || maxSize <= 0) {
        return;
    }
    const int largerSide = std::max(raster.cols, raster.rows);
    if (largerSide <= maxSize) {
        showRaster(raster);
        return;
    }
    const double scale = static_cast<double>(maxSize) / static_cast<double>(largerSide);
    const cv::Size resampledSize(std::max(1, static_cast<int>(std::lround(raster.cols * scale))),
                                 std::max(1, static_cast<int>(std::lround(raster.rows * scale))));
    cv::Mat resampledRaster;
    cv::resize(raster, resampledRaster, resampledSize, 0., 0., cv::INTER_AREA);
    showRaster(resampledRaster);
#endif
}


void TestTools::showRasters(cv::Mat& raster1, cv::Mat& raster2)
{
#if defined(_DEBUG) && defined(_WIN32)
    cv::Mat combinedRaster;
    cv::hconcat(raster1, cv::Mat::zeros(raster1.rows, 1, raster1.type()), combinedRaster);
    cv::hconcat(combinedRaster, raster2, combinedRaster);

    cv::namedWindow("Display window", cv::WINDOW_AUTOSIZE);
    cv::imshow("Display window", combinedRaster);
    cv::waitKey(0);
#endif
}


void TestTools::writePNG(cv::Mat raster, const std::string& filePath)
{
    /* create file */
    FILE* fp = fopen(filePath.c_str(), "wb");
    if (!fp) {
        RAISE_RUNTIME_ERROR << "File " << filePath << " could not be opened for writing";
    }

    try {
        /* initialize stuff */
        png_structp pngStruct = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);

        if (!pngStruct) {
            RAISE_RUNTIME_ERROR << "png_create_write_struct failed";
        }

        png_infop pngInfo = png_create_info_struct(pngStruct);
        if (!pngInfo) {
            RAISE_RUNTIME_ERROR << "png_create_info_struct failed";
        }

        if (setjmp(png_jmpbuf(pngStruct))) {
            RAISE_RUNTIME_ERROR << "Error during init_io";
        }

        png_init_io(pngStruct, fp);


        /* write header */
        if (setjmp(png_jmpbuf(pngStruct))) {
            RAISE_RUNTIME_ERROR << "Error during writing header";
        }
        const int width = raster.cols;
        const int height = raster.rows;
        const int bitDepth = (int)(raster.elemSize1()*8);
        const int colorType = (raster.channels() == 3) ? PNG_COLOR_TYPE_RGB : PNG_COLOR_TYPE_GRAY;
        png_set_IHDR(pngStruct, pngInfo, width, height,
            bitDepth, colorType, PNG_INTERLACE_NONE,
            PNG_COMPRESSION_TYPE_BASE, PNG_FILTER_TYPE_BASE);

        png_write_info(pngStruct, pngInfo);
        if (littleEndian() && png_get_bit_depth(pngStruct, pngInfo) > 8) {
            png_set_swap(pngStruct);
        }

        /* write bytes */
        if (setjmp(png_jmpbuf(pngStruct))) {
            RAISE_RUNTIME_ERROR << "Error during writing bytes";
        }
        if (!raster.isContinuous()) {
            RAISE_RUNTIME_ERROR << "Continuous raster expected";
        }
        std::vector<uint8_t*> rows(raster.rows);
        const size_t stride = raster.elemSize() * raster.cols;
        size_t offset = 0;
        for (int row = 0; row < raster.rows; ++row, offset += stride) {
            rows[row] = raster.data + offset;
        }

        png_write_image(pngStruct, rows.data());


        /* end write */
        if (setjmp(png_jmpbuf(pngStruct))) {
            RAISE_RUNTIME_ERROR << "Error during end of write";
        }

        png_write_end(pngStruct, NULL);

        png_destroy_write_struct(&pngStruct, &pngInfo);
    }
    catch (std::exception&) {
        if (fp)
            fclose(fp);
        throw;
    }

    if (fp)
        fclose(fp);
}

void TestTools::readPNG(const std::string& filePath, cv::OutputArray output)
{
    char header[8]; // 8 is the maximum size that can be checked

    /* open file and test for it being a png */
    FILE* fp = fopen(filePath.c_str(), "rb");
    if (!fp) {
        RAISE_RUNTIME_ERROR << "File " << filePath << " could not be opened for reading.";
    }

    try {
        fread(header, 1, 8, fp);

        if (png_sig_cmp(reinterpret_cast<png_const_bytep>(header), 0, 8)) {
            RAISE_RUNTIME_ERROR << "File " << filePath << "bis not recognized as a PNG file";
        }


        /* initialize stuff */
        png_structp pngStruct = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);

        if (!pngStruct) {
            RAISE_RUNTIME_ERROR << "[read_png_file] png_create_read_struct failed";
        }

        png_infop pngInfo = png_create_info_struct(pngStruct);
        if (!pngInfo) {
            RAISE_RUNTIME_ERROR << "[read_png_file] png_create_info_struct failed";
        }

        if (setjmp(png_jmpbuf(pngStruct))) {
            RAISE_RUNTIME_ERROR << "[read_png_file] Error during init_io";
        }

        png_init_io(pngStruct, fp);
        png_set_sig_bytes(pngStruct, 8);

        png_read_info(pngStruct, pngInfo);

        if (littleEndian() && png_get_bit_depth(pngStruct, pngInfo) > 8) {
            png_set_swap(pngStruct);
        }

        png_uint_32 width = png_get_image_width(pngStruct, pngInfo);
        png_uint_32 height = png_get_image_height(pngStruct, pngInfo);
        png_byte bitDepth = png_get_bit_depth(pngStruct, pngInfo);
        uint8_t dataType = (bitDepth > 8) ? CV_16U : CV_8U;

        png_read_update_info(pngStruct, pngInfo);
        int channels = png_get_channels(pngStruct, pngInfo);

        /* read file */
        if (setjmp(png_jmpbuf(pngStruct))) {
            RAISE_RUNTIME_ERROR << "[read_png_file] Error during read_image";
        }

        output.create(height, width, CV_MAKETYPE(dataType, channels));
        cv::Mat raster = output.getMat();

        std::vector<uint8_t*> rows(raster.rows);
        const size_t stride = raster.elemSize() * raster.cols;
        size_t offset = 0;
        for (int row = 0; row < raster.rows; ++row, offset += stride) {
            rows[row] = raster.data + offset;
        }

        png_read_image(pngStruct, rows.data());

        png_destroy_read_struct(&pngStruct, &pngInfo, nullptr);
    }
    catch (std::exception&) {
        if (fp) {
            fclose(fp);
        }
        throw;
    }

    fclose(fp);
}

void TestTools::readTiffDirectory(const std::string& filePath, int dirNum, cv::OutputArray output) {
    auto tiffFile= slideio::TiffTools::openTiffFile(filePath);
    slideio::TiffDirectory dir;
    slideio::TiffTools::scanTiffDirTags(tiffFile, dirNum, 0, dir);
    if(dir.tiled) {
        RAISE_RUNTIME_ERROR << "Tiled tiff is not supported";
    } else {
        slideio::TiffTools::readStripedDir(tiffFile, dir, output);
    }
}

void TestTools::readTiffDirectories(const std::string& filePath, const std::vector<int>& dirIndices, cv::OutputArray output) {
    slideio::TIFFKeeper tiffFile(slideio::TiffTools::openTiffFile(filePath));
    int dirs = slideio::TiffTools::getNumberOfDirectories(tiffFile.getHandle());
    std::vector<int> indices = slideio::Tools::completeChannelList(dirIndices, dirs);
    std::vector<cv::Mat> images;
    for(auto dirNum: indices) {
        cv::Mat image;
        slideio::TiffDirectory dir;
        slideio::TiffTools::scanTiffDirTags(tiffFile.getHandle(), dirNum, 0, dir);
        if (dir.tiled) {
            RAISE_RUNTIME_ERROR << "Tiled tiff is not supported";
        }
        else {
            slideio::TiffTools::readStripedDir(tiffFile.getHandle(), dir, image);
            images.push_back(image);
        }
    }
    cv::merge(images, output);
}

size_t TestTools::countNonZero(const cv::Mat& source) {
    cv::Mat array = source.reshape( 1, 1);
    return cv::countNonZero(array);
}

void TestTools::multiThreadedTest(const std::string& filePath, slideio::ImageDriver& driver, int numberRois, int numThreads) {
    std::shared_ptr<slideio::CVSlide> slide = driver.openFile(filePath);
    ASSERT_TRUE(slide);
    const int numScenes = slide->getNumScenes();
    ASSERT_GE(numScenes, 1);
    std::shared_ptr<slideio::CVScene> scene = slide->getScene(0);
    EXPECT_TRUE(scene.get() != nullptr);
    cv::Rect rect = scene->getRect();
    const cv::Size blockSize(std::min(500, rect.width / 3), std::min(500, rect.height / 3));
    const cv::Size resampledSize(blockSize.width / 2, blockSize.height / 2);
    const int maxX = rect.width - blockSize.width;
    const int maxY = rect.height - blockSize.height;

    int dx = maxX / numberRois;
    int dy = maxY / numberRois;
    int x = 0;
    int y = 0;

    std::vector<std::tuple<cv::Rect, cv::Size>> rois(numberRois);
    for (int i = 0; i < numberRois; ++i) {
        cv::Point pnt(x, y);
        rois[i] = { cv::Rect(pnt, blockSize), resampledSize };
        x += dx;
        y += dy;
    }

    std::mutex mapMutex;
    std::vector<cv::Mat> testRasters(rois.size());

    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_int_distribution<> dis(0, static_cast<int>(rois.size()) - 1);

    auto worker = [&scene, &rois, &mapMutex, &testRasters, &dis, &gen]() {
        int index = dis(gen);
        auto [roi, blockSize] = rois[index];
        cv::Mat raster;
        scene->readResampled4DBlock(roi, blockSize, { 0, 1 }, { 0,1 }, raster);
        {
            std::lock_guard<std::mutex> lock(mapMutex);
            if (testRasters[index].empty()) {
                testRasters[index] = raster;
            }
            else {
                TestTools::compareRasters(testRasters[index], raster);
            }
        }
        };

    std::vector<std::thread> threads;
    threads.reserve(numThreads);
    for (int i = 0; i < numThreads; ++i) {
        threads.emplace_back(worker);
    }
    for (auto& t : threads) {
        t.join();
    }
}

namespace
{
    // Byte-exact and NaN-safe. cv::norm(a, b, NORM_INF) returns NaN when the
    // data contains NaN, and NaN != 0.0 is true, so a float scene with
    // legitimate NaNs -- CZI Gray32/Gray64 -- reported a mismatch even when the
    // two reads returned the same bytes. Comparing the bytes is what "the
    // concurrent read returned the same data" actually means, and it stays
    // exact for integer data.
    bool rastersAreByteIdentical(const cv::Mat& left, const cv::Mat& right) {
        if (left.size() != right.size() || left.type() != right.type()) {
            return false;
        }
        const size_t rowBytes = static_cast<size_t>(left.cols) * left.elemSize();
        for (int row = 0; row < left.rows; ++row) {
            if (std::memcmp(left.ptr(row), right.ptr(row), rowBytes) != 0) {
                return false;
            }
        }
        return true;
    }

    // The channel list the given entry shape reads with. Empty means "all
    // channels", which is a different code path in every driver from an
    // explicit list of all of them.
    std::vector<int> channelsForPath(TestTools::ConcurrentReadPath path, int numChannels) {
        switch (path) {
        case TestTools::ConcurrentReadPath::SingleChannel:
            return {numChannels - 1};
        case TestTools::ConcurrentReadPath::ChannelSubset:
            // Reversed, so the driver cannot pass by reading channels in
            // storage order. One channel scenes have no subset to take.
            return numChannels > 1 ? std::vector<int>{numChannels - 1, 0}
                                   : std::vector<int>{0};
        case TestTools::ConcurrentReadPath::AllChannels:
        case TestTools::ConcurrentReadPath::Level:
        default:
            return {};
        }
    }

    const char* pathName(TestTools::ConcurrentReadPath path) {
        switch (path) {
        case TestTools::ConcurrentReadPath::SingleChannel: return "SingleChannel";
        case TestTools::ConcurrentReadPath::ChannelSubset: return "ChannelSubset";
        case TestTools::ConcurrentReadPath::Level:         return "Level";
        case TestTools::ConcurrentReadPath::AllChannels:
        default:                                           return "AllChannels";
        }
    }
}

void TestTools::concurrentReadIdentityTest(const std::string& filePath,
                                           slideio::ImageDriver& driver,
                                           int sceneIndex,
                                           int numRois,
                                           int numThreads,
                                           int readsPerThread,
                                           ConcurrentReadPath path) {
    SCOPED_TRACE(std::string("read path ") + pathName(path));
    std::shared_ptr<slideio::CVSlide> slide = driver.openFile(filePath);
    ASSERT_TRUE(slide);
    ASSERT_GT(slide->getNumScenes(), sceneIndex);
    std::shared_ptr<slideio::CVScene> scene = slide->getScene(sceneIndex);
    ASSERT_TRUE(scene);

    const cv::Rect sceneRect = scene->getRect();
    // Small enough that numRois of them fit, big enough to span several codec
    // tiles so that tile assembly is exercised rather than a single tile. Also
    // clamped to the scene's own extent: this helper is reused across every
    // scene of multi-scene formats (concurrentReadIdentityTestAllScenes), and
    // auxiliary scenes -- thumbnail, label, overview -- can be smaller than the
    // 16 px floor below. Without this clamp the block would exceed the scene,
    // maxX/maxY would collapse to 0, and every ROI would reach past the scene
    // bound into whatever undefined per-driver behaviour that produces.
    const cv::Size blockSize(std::min(sceneRect.width,  std::min(512, std::max(16, sceneRect.width / 4))),
                             std::min(sceneRect.height, std::min(512, std::max(16, sceneRect.height / 4))));
    ASSERT_GT(blockSize.width, 0);
    ASSERT_GT(blockSize.height, 0);

    const int maxX = std::max(0, sceneRect.width - blockSize.width);
    const int maxY = std::max(0, sceneRect.height - blockSize.height);

    std::vector<cv::Rect> rois;
    rois.reserve(numRois);
    for (int i = 0; i < numRois; ++i) {
        const int x = (numRois == 1) ? 0 : (maxX * i) / (numRois - 1);
        const int y = (numRois == 1) ? 0 : (maxY * i) / (numRois - 1);
        rois.emplace_back(cv::Point(sceneRect.x + x, sceneRect.y + y), blockSize);
    }

    const std::vector<int> channels = channelsForPath(path, scene->getNumChannels());
    // One read through the shape under test. Both the baseline and the threads
    // go through this, so they cannot drift apart.
    const auto readOne = [path, &channels, blockSize](slideio::CVScene& target,
                                                      const cv::Rect& roi,
                                                      cv::OutputArray output) {
        if (path == ConcurrentReadPath::Level) {
            // Level 0 is the scene's own resolution, so the ROI needs no
            // rescaling and the comparison stays byte-exact.
            target.readResampledLevelBlockChannels(0, roi, blockSize, channels, output);
        }
        else {
            target.readResampledBlockChannels(roi, blockSize, channels, output);
        }
    };

    // Baseline, single-threaded. Native size: no resampling, so a mismatch is a
    // read bug and not an interpolation difference.
    std::vector<cv::Mat> baseline(rois.size());
    for (size_t i = 0; i < rois.size(); ++i) {
        readOne(*scene, rois[i], baseline[i]);
        ASSERT_FALSE(baseline[i].empty()) << "baseline roi " << i << " came back empty";
    }

    std::atomic<int> mismatches{0};
    std::atomic<int> exceptions{0};
    std::vector<std::thread> threads;
    threads.reserve(numThreads);
    for (int t = 0; t < numThreads; ++t) {
        threads.emplace_back([&, t]() {
            for (int r = 0; r < readsPerThread; ++r) {
                for (size_t i = 0; i < rois.size(); ++i) {
                    // Stagger the starting ROI per thread: with numThreads > rois.size()
                    // (the default 16 threads over 8 ROIs), threads t and t + rois.size()
                    // land on the SAME region at the same moment. That collision is the
                    // point -- it is what makes this a real contention/race detector on a
                    // shared region rather than just a parallel smoke test.
                    const size_t index = (i + static_cast<size_t>(t)) % rois.size();
                    try {
                        cv::Mat raster;
                        readOne(*scene, rois[index], raster);
                        if (!rastersAreByteIdentical(raster, baseline[index])) {
                            ++mismatches;
                        }
                    }
                    catch (const std::exception&) {
                        ++exceptions;
                    }
                }
            }
        });
    }
    for (auto& thread : threads) {
        thread.join();
    }

    EXPECT_EQ(exceptions.load(), 0) << "concurrent reads threw";
    EXPECT_EQ(mismatches.load(), 0)
        << "concurrent reads returned different pixels than the single-threaded "
           "baseline -- this is data corruption, not a performance problem";
}

void TestTools::concurrentReadIdentityTestAllPaths(const std::string& filePath,
                                                   slideio::ImageDriver& driver,
                                                   int sceneIndex,
                                                   int numRois,
                                                   int numThreads,
                                                   int readsPerThread) {
    const ConcurrentReadPath paths[] = {
        ConcurrentReadPath::AllChannels,
        ConcurrentReadPath::SingleChannel,
        ConcurrentReadPath::ChannelSubset,
        ConcurrentReadPath::Level
    };
    for (const ConcurrentReadPath path : paths) {
        concurrentReadIdentityTest(filePath, driver, sceneIndex, numRois,
                                   numThreads, readsPerThread, path);
        if (::testing::Test::HasFatalFailure()) {
            return;
        }
    }
}

void TestTools::concurrentReadIdentityTestAllScenes(const std::string& filePath,
                                                    slideio::ImageDriver& driver,
                                                    int numRois,
                                                    int numThreads,
                                                    int readsPerThread) {
    std::shared_ptr<slideio::CVSlide> slide = driver.openFile(filePath);
    ASSERT_TRUE(slide);
    const int numScenes = slide->getNumScenes();
    ASSERT_GE(numScenes, 1);
    for (int sceneIndex = 0; sceneIndex < numScenes; ++sceneIndex) {
        SCOPED_TRACE("scene index " + std::to_string(sceneIndex));
        concurrentReadIdentityTest(filePath, driver, sceneIndex, numRois,
                                   numThreads, readsPerThread);
    }
}

std::shared_ptr<slideio::CVScene> TestTools::findScene(std::shared_ptr<slideio::CVSlide> slide, const std::string& name)
{
    const int numScenes = slide->getNumScenes();
    for (int i = 0; i < numScenes; ++i) {
        std::shared_ptr<slideio::CVScene> scene = slide->getScene(i);
        std::string sceneName = scene->getName();
        if (sceneName == name)  {
            return scene;
        }
    }
    throw std::runtime_error("Scene not found");
}
