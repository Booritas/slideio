// This file is part of slideio project.
// It is subject to the license terms in the LICENSE file found in the top-level directory
// of this distribution and at http://slideio.com/license.html.
#include "slideio/slideio/imagedrivermanager.hpp"

#include "slideio/core/exceptions.hpp"
#include "slideio/core/imagedriver.hpp"
#include "slideio/drivers/afi/afiimagedriver.hpp"
#include "slideio/drivers/czi/cziimagedriver.hpp"
#include "slideio/drivers/dcm/dcmimagedriver.hpp"
#include "slideio/drivers/gdal/gdalimagedriver.hpp"
#include "slideio/drivers/scn/scnimagedriver.hpp"
#include "slideio/drivers/svs/svsimagedriver.hpp"
#include "slideio/drivers/svs/phtiffimagedriver.hpp"
#include "slideio/drivers/zvi/zviimagedriver.hpp"
#include "slideio/drivers/ndpi/ndpiimagedriver.hpp"
#include "slideio/drivers/vsi/vsiimagedriver.hpp"
#include "slideio/drivers/pke/pkeimagedriver.hpp"
#include "slideio/drivers/ome-tiff/otimagedriver.hpp"
#include "slideio/drivers/mrxs/mrxsimagedriver.hpp"
#include "slideio/drivers/bif/bifimagedriver.hpp"
#include "slideio/drivers/lif/lifimagedriver.hpp"
#include "slideio/drivers/nd2/nd2imagedriver.hpp"
#include "slideio/core/log.hpp"
#include "slideio/imagetools/tiffmessagehandler.hpp"
#include <mutex>

using namespace slideio;
std::map<std::string, std::shared_ptr<ImageDriver>> ImageDriverManager::driverMap;

ImageDriverManager::ImageDriverManager()
{
    SLIDEIO_LOG(INFO) << "Create ImageDriverManager";
}

ImageDriverManager::~ImageDriverManager()
{
    SLIDEIO_LOG(INFO) << "Destroy ImageDriverManager";
}

std::vector<std::string> ImageDriverManager::getDriverIDs()
{
    initialize();
    std::vector<std::string> ids;
    for(const auto drv : driverMap){
        ids.push_back(drv.first);
    }
    return ids;
}

std::shared_ptr<slideio::ImageDriver> ImageDriverManager::findDriver(const std::string& filePath)
{
    initialize();
    std::string driverOrder[] = { "OMETIFF", "SVS", "CZI", "AFI", "SCN", "DCM", "ZVI", "NDPI", "VSI", "QPTIFF", "PHTIFF", "MRXS", "BIF", "LIF", "ND2", "GDAL" };
    for (const auto& driverID : driverOrder) {
        auto itDriver = driverMap.find(driverID);
        if (itDriver != driverMap.end()) {
            auto driver = itDriver->second;
            if(driver->canOpenFile(filePath)) {
                return driver;
            }
        }
    } 
    return nullptr;
}

void ImageDriverManager::initialize()
{
    // call_once, not the emptiness check it replaces: two first calls on
    // different threads both saw an empty map and populated it concurrently,
    // which corrupts the heap (ImageDriverManagerInit in the tests reproduces
    // it). The Python binding was shielded by the GIL until open_slide started
    // releasing it. Once the flag is set the map is only ever read.
    static std::once_flag once;
    std::call_once(once, []
    {
        SLIDEIO_LOG(INFO) << "Initialization ImageDriverManager";
        installTiffMessageHandlers();
        {
            std::shared_ptr<ImageDriver> driver { std::make_shared<ometiff::OTImageDriver>() };
            driverMap[driver->getID()] = driver;
        }
        {
            auto driver = std::make_shared<SVSImageDriver>();
            driverMap[driver->getID()] = driver;
        }
        {
            auto driver = std::make_shared<PHTIFFImageDriver>();
            driverMap[driver->getID()] = driver;
        }
        {
            auto driver = std::make_shared<CZIImageDriver>();
            driverMap[driver->getID()] = driver;
        }
        {
            std::shared_ptr<ImageDriver> driver { std::make_shared<AFIImageDriver>() };
            driverMap[driver->getID()] = driver;
        }
        {
            std::shared_ptr<ImageDriver> driver { std::make_shared<SCNImageDriver>() };
            driverMap[driver->getID()] = driver;
        }
        {
            std::shared_ptr<ImageDriver> driver { std::make_shared<DCMImageDriver>() };
            driverMap[driver->getID()] = driver;
        }
        {
            std::shared_ptr<ImageDriver> driver { std::make_shared<ZVIImageDriver>() };
            driverMap[driver->getID()] = driver;
        }
        {
            std::shared_ptr<ImageDriver> driver { std::make_shared<NDPIImageDriver>() };
            driverMap[driver->getID()] = driver;
        }
        {
            std::shared_ptr<ImageDriver> driver { std::make_shared<VSIImageDriver>() };
            driverMap[driver->getID()] = driver;
        }
        {
            std::shared_ptr<ImageDriver> driver { std::make_shared<PKEImageDriver>() };
            driverMap[driver->getID()] = driver;
        }
        {
            std::shared_ptr<ImageDriver> driver { std::make_shared<MRXSImageDriver>() };
            driverMap[driver->getID()] = driver;
        }
        {
            std::shared_ptr<ImageDriver> driver { std::make_shared<BIFImageDriver>() };
            driverMap[driver->getID()] = driver;
        }
        {
            std::shared_ptr<ImageDriver> driver { std::make_shared<LIFImageDriver>() };
            driverMap[driver->getID()] = driver;
        }
        {
            std::shared_ptr<ImageDriver> driver { std::make_shared<ND2ImageDriver>() };
            driverMap[driver->getID()] = driver;
        }
        {
            auto driver = std::make_shared<GDALImageDriver>();
            driverMap[driver->getID()] = driver;
        }
    });
}

std::shared_ptr<CVSlide> ImageDriverManager::openSlide(const std::string& filePath, const std::string& driverName)
{
    return openSlide(filePath, driverName, DriverOptions());
}

std::shared_ptr<CVSlide> ImageDriverManager::openSlide(const std::string& filePath, const std::string& driverName,
                                                       const std::map<std::string, std::string>& options)
{
    initialize();
    // Every key is validated before a driver is chosen or the file touched, so a typo is
    // reported as itself and never as a file the driver could not open.
    auto driverOf = [](const std::string& prefix) -> std::shared_ptr<ImageDriver> {
        for (const auto& entry : driverMap) {
            if (optionKeyOf(entry.first, "") == optionKeyOf(prefix, "")) {
                return entry.second;
            }
        }
        return nullptr;
    };
    for (const auto& option : options) {
        const OptionKey key = splitOptionKey(option.first);
        if (key.driver.empty()) {
            RAISE_RUNTIME_ERROR << "open option '" << option.first
                << "' names no driver: options are written <driver>.<name>";
        }
        if (!driverOf(key.driver)) {
            RAISE_RUNTIME_ERROR << "open option '" << option.first << "': unknown driver '" << key.driver << "'";
        }
    }
    std::shared_ptr<slideio::ImageDriver> driver;
    if(driverName.compare("AUTO")==0 || driverName.empty()) {
        driver = findDriver(filePath);
        if(!driver.get()) {
            RAISE_RUNTIME_ERROR << "Cannot find driver for file " << filePath << ". Try to define driver manually.";
        }
    }
    else {
        auto it = driverMap.find(driverName);
        if (it == driverMap.end())
            throw std::runtime_error("ImageDriverManager: Unknown driver " + driverName);
        driver = it->second;
    }
    DriverOptions own;
    for (const auto& option : options) {
        const OptionKey key = splitOptionKey(option.first);
        if (driverOf(key.driver) == driver) {
            own[key.name] = option.second;
        }
    }
	auto slide = driver->openFile(filePath, own);
	slide->setDriverId(driver->getID());
    return slide;
}

void ImageDriverManager::setLogLevel(const std::string &level) {
    if(level.compare("INFO")==0) {
        slideio::setLogThreshold(static_cast<int>(slideio::LogLevel::Info));
    } else if(level.compare("WARNING")==0) {
        slideio::setLogThreshold(static_cast<int>(slideio::LogLevel::Warning));
    } else if(level.compare("ERROR")==0) {
        slideio::setLogThreshold(static_cast<int>(slideio::LogLevel::Error));
    } else if(level.compare("FATAL")==0) {
        slideio::setLogThreshold(static_cast<int>(slideio::LogLevel::Fatal));
    }
    // Unrecognised strings are ignored, not rejected. Python callers depend on
    // this not throwing. See design spec section 4.4.3.
}

std::string ImageDriverManager::getVersion()
{
	return SLIDEIO_VERSION;
}