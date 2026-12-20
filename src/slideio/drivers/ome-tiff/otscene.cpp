// This file is part of slideio project.
// It is subject to the license terms in the LICENSE file found in the top-level directory
// of this distribution and at http://slideio.com/license.html.

#include "slideio/drivers/ome-tiff/otscene.hpp"
#include "slideio/core/channelattributes.hpp"

#include <algorithm>
#include <filesystem>
#include <set>
#include <utility>

#include "slideio/imagetools/tifftools.hpp"
#include "slideio/drivers/ome-tiff/ottools.hpp"
#include "slideio/drivers/ome-tiff/otstructs.hpp"
#include "slideio/core/tools/tools.hpp"
#include "slideio/core/tools/cvtools.hpp"
#include "slideio/core/tools/color_tools.hpp"
#include "slideio/imagetools/libtiff.hpp"
#include "slideio/drivers/ome-tiff/tiffdata.hpp"
#include <tinyxml2.h>

#include "slideio/core/log.hpp"

using namespace slideio;
using namespace slideio::ometiff;

struct BlockInfo
{
    const LevelInfo* levelInfo = nullptr;
    int zSliceIndex = -1;
    int tFrameIndex = -1;
	std::vector<int> tiffDataIndices;
    OTReadContext* context = nullptr;
};


OTScene::OTScene(const ImageData& imageData, int sceneIndex, const std::string& driverId)
    : m_contextPool([]() { return std::make_unique<OTReadContext>(); }) {
    m_imageXml = imageData.imageXml;
    m_imageDoc = imageData.doc;
    m_imageId = imageData.imageId;
    m_filePath = imageData.imageFilePath;
	m_sceneIndex = sceneIndex;
    m_driverId = driverId;
    initialize();
}

void OTScene::extractMagnificationFromMetadata() {
	SLIDEIO_LOG(INFO) << "OTScene: Extracting magnification from xml metadata for image: " << m_imageId;
    tinyxml2::XMLElement* xmlInstrumentRef = m_imageXml->FirstChildElement("InstrumentRef");
    const char* instrumentRef = nullptr;
    if (xmlInstrumentRef) {
        instrumentRef = xmlInstrumentRef->Attribute("ID");
    }
    tinyxml2::XMLElement* xmlObjectiveRef = m_imageXml->FirstChildElement("ObjectiveSettings");
    const char* objectiveRef = nullptr;
    if (xmlObjectiveRef) {
        objectiveRef = xmlObjectiveRef->Attribute("ID");
    }
    if (instrumentRef != nullptr && objectiveRef != nullptr) {
        tinyxml2::XMLElement* xmlRoot = m_imageDoc->RootElement();
        for (tinyxml2::XMLElement* xmlInstrument = xmlRoot->FirstChildElement("Instrument");
             xmlInstrument != nullptr;
             xmlInstrument = xmlInstrument->NextSiblingElement("Instrument")) {
            const char* id = xmlInstrument->Attribute("ID");
            if (id != nullptr && strcmp(id, instrumentRef) == 0) {
                for (tinyxml2::XMLElement* xmlObjective = xmlInstrument->FirstChildElement("Objective");
                     xmlObjective != nullptr;
                     xmlObjective = xmlObjective->NextSiblingElement("Objective")) {
                    const char* objId = xmlObjective->Attribute("ID");
                    if (objId != nullptr && strcmp(objId, objectiveRef) == 0) {
                        xmlObjective->QueryDoubleAttribute("NominalMagnification", &m_magnification);
                        break;
                    }
                }
                break;
            }
        }
    }
    else {
        tinyxml2::XMLElement* xmlRoot = m_imageDoc->RootElement();
        tinyxml2::XMLElement* xmlInstrument = xmlRoot->FirstChildElement("Instrument");
        if(xmlInstrument != nullptr) {
            tinyxml2::XMLElement* xmlObjective = xmlInstrument->FirstChildElement("Objective");
            if(xmlObjective) {
                m_magnification = xmlObjective->DoubleAttribute("NominalMagnification", 0);
            }
        }
    }
	SLIDEIO_LOG(INFO) << "OTScene: Magnification extracted: " << m_magnification;
}

void OTScene::extractTiffData(tinyxml2::XMLElement* pixels, TIFFFiles& files) {
	SLIDEIO_LOG(INFO) << "OTScene: Extracting TiffData from xml metadata for image: " << m_imageId;

    for (tinyxml2::XMLElement* xmlTiffData = pixels->FirstChildElement("TiffData");
         xmlTiffData != nullptr;
         xmlTiffData = xmlTiffData->NextSiblingElement("TiffData")) {
        try {
            TiffData tiffData;
            tiffData.init(m_filePath, files, m_dimensionOrder, m_numChannels, m_numZSlices, m_numTFrames, xmlTiffData);
            m_tiffData.push_back(tiffData);
        }
        catch (std::exception& e) {
			SLIDEIO_LOG(WARNING) << "OTScene: failed to extract TiffData element from xml metadata: " << e.what();
        }
    }
    if (m_tiffData.empty()) {
        RAISE_RUNTIME_ERROR << "OTScene: no valid TiffData elements in the xml metadata";
    }
	SLIDEIO_LOG(INFO) << "OTScene: TiffData successfully extracted for image: " << m_imageId;
}

void OTScene::extractImageIndex() {
	SLIDEIO_LOG(INFO) << "OTScene: Extracting image index from m_imageId: " << m_imageId;
    const std::string prefix = "Image:";
    size_t pos = m_imageId.find(prefix);
    if (pos != std::string::npos) {
        pos += prefix.length();
        std::string indexStr = m_imageId.substr(pos);
        try {
            m_imageIndex = std::stoi(indexStr);
        }
        catch (const std::invalid_argument&) {
            SLIDEIO_LOG(WARNING) << "OTScene: invalid digital index in m_imageId: " << m_imageId;
        }
        catch (const std::out_of_range&) {
            SLIDEIO_LOG(WARNING) << "OTScene: digital index out of range in m_imageId: " << m_imageId;
        }
    }
    SLIDEIO_LOG(INFO) << "OTScene: Image index successfully extracted: " << m_imageIndex;
}

LevelInfo OTScene::extractLevelInfo(const TiffDirectory& dir, int index) const {
    LevelInfo level;
    level.setLevel(index);
    double coefX = static_cast<double>(dir.width) / static_cast<double>(m_imageSize.width);
    double coefY = static_cast<double>(dir.height) / static_cast<double>(m_imageSize.height);
    double scale = std::max(coefX, coefY);
    level.setMagnification(m_magnification * scale);
    level.setSize(Size(dir.width, dir.height));
    level.setScale(scale);
    level.setTileSize(Size(dir.tileWidth, dir.tileHeight));
    return level;
}

void OTScene::extractImagePyramids() {
	SLIDEIO_LOG(INFO) << "OTScene: Extracting image pyramids for image: " << m_imageId;
    if (!m_tiffData.empty()) {
        const TiffDirectory& directory = m_tiffData.front().getTiffDirectory(0);
        const int levels = static_cast<int>(directory.subdirectories.size()) + 1;
        m_levels.reserve(levels);
        m_levels.push_back(extractLevelInfo(directory, 0));
        for (int i = 1; i < levels; ++i) {
            const auto& subDir = directory.subdirectories[i - 1];
            m_levels.push_back(extractLevelInfo(subDir, i));
        }
    }
	SLIDEIO_LOG(INFO) << "OTScene: Image pyramids successfully extracted for image: " << m_imageId << ". Number of levels: " << m_levels.size();
}

void OTScene::initialize() {
	SLIDEIO_LOG(INFO) << "OTScene: Initializing scene for image: " << m_imageId;
    if (m_imageXml == nullptr || m_imageDoc == nullptr) {
        RAISE_RUNTIME_ERROR << "OTScene: Image xml is not set";
    }
    const char* name = m_imageXml->Attribute("Name");
    m_imageName = (name == nullptr || *name == '\0') ? m_imageId : name;

    tinyxml2::XMLElement* pixels = m_imageXml->FirstChildElement("Pixels");
    if (!pixels) {
        RAISE_RUNTIME_ERROR << "OTScene; missing required Pixels element in the xml metadata";
    }
    const char* dimOrder = pixels->Attribute("DimensionOrder");
    if (!dimOrder) {
        RAISE_RUNTIME_ERROR << "OTScene: missing required DimensionOrder attribute in the xml metadata";
    }
    m_dimensionOrder = dimOrder;
    const char* pixelType = pixels->Attribute("Type");
    if (!pixelType) {
        pixelType = pixels->Attribute("PixelType");
	}
    if (!pixelType) {
        RAISE_RUNTIME_ERROR << "OTScene: missing required Type attribute in the xml metadata";
    }
    m_dataType = OTTools::stringToDataType(pixelType);
    if (m_dataType == DataType::DT_Unknown) {
        RAISE_RUNTIME_ERROR << "OTScene: unsupported pixel type: " << pixelType;
    }
    m_numChannels = pixels->IntAttribute("SizeC", 0);
    if (m_numChannels <= 0) {
        RAISE_RUNTIME_ERROR << "OTScene: invalid number of channels: " << m_numChannels;
    }
    m_numZSlices = pixels->IntAttribute("SizeZ", 0);
    if (m_numZSlices <= 0) {
        RAISE_RUNTIME_ERROR << "OTScene: invalid number of z-slices: " << m_numZSlices;
    }
    m_numTFrames = pixels->IntAttribute("SizeT", 0);
    if (m_numTFrames <= 0) {
        RAISE_RUNTIME_ERROR << "OTScene: invalid number of time frames: " << m_numTFrames;
    }
    m_imageSize.width = pixels->IntAttribute("SizeX", 0);
    m_imageSize.height = pixels->IntAttribute("SizeY", 0);
    if (m_imageSize.width <= 0 || m_imageSize.height <= 0) {
        RAISE_RUNTIME_ERROR << "OTScene: invalid image size: " << m_imageSize.width << "x" << m_imageSize.height;
    }
    // Optional, and 0 when absent rather than inferred from Type: a file that
    // does not say how many bits carry data must not be mistaken for one saying
    // that all of them do.
    m_significantBits = pixels->IntAttribute("SignificantBits", 0);

    m_bigEndian = pixels->BoolAttribute("BigEndian", false);
    if (m_bigEndian) {
        SLIDEIO_LOG(INFO) << "OTScene: BigEndian pixel order is declared in metadata";
    }

    m_zResolution = OTTools::readZSliceResolution(pixels);
    m_tResolution = OTTools::readTFrameResolution(pixels);

    bool resolutionProcessed = false;
    double xRes = pixels->DoubleAttribute("PhysicalSizeX", 0.);
    double yRes = pixels->DoubleAttribute("PhysicalSizeY", 0.);
    // The schema default for PhysicalSize*Unit is the micrometre, as in
    // OTTools::readZSliceResolution.
    const char* xUnits = pixels->Attribute("PhysicalSizeXUnit");
    const char* yUnits = pixels->Attribute("PhysicalSizeYUnit");
    if (xUnits == nullptr) xUnits = "\xC2\xB5m";
    if (yUnits == nullptr) yUnits = "\xC2\xB5m";
    if (xRes > 0 && yRes > 0) {
        const auto xFactor = OTTools::lengthUnitToMeters(xUnits);
        const auto yFactor = OTTools::lengthUnitToMeters(yUnits);
        if (xFactor && yFactor) {
            m_resolution.x = xRes * *xFactor;
            m_resolution.y = yRes * *yFactor;
            resolutionProcessed = true;
        }
        else {
            // A unit we cannot read is not a licence to call the number metres.
            // The TIFF directory resolution below may well be right; use it.
            SLIDEIO_LOG(WARNING) << "OTScene: unreadable PhysicalSize unit '"
                << (xFactor ? yUnits : xUnits) << "' in image " << m_imageId
                << "; using the TIFF directory resolution";
        }
    }

    extractImageIndex();
    auto borrow = acquireContext();
    extractTiffData(pixels, borrow.as<OTReadContext>().files);
    extractMagnificationFromMetadata();
    initializeChannelAttributes(pixels);
    initializePlaneTimes(pixels);


    int width = m_imageSize.width;
    int height = m_imageSize.height;
    auto dir = m_tiffData.front().getTiffDirectory(0);
    m_compression = dir.slideioCompression;
    if (!resolutionProcessed) {
        m_resolution = dir.res;
    }
    m_colorProfile = ColorProfile(dir.iccProfile);

    extractImagePyramids();
    SLIDEIO_LOG(INFO) << "OTScene: Scene " << m_imageId << " is successfully initialized.";

}

void OTScene::initializeChannelAttributes(tinyxml2::XMLElement* pixels) {
	SLIDEIO_LOG(INFO) << "OTScene: Initializing channel names for image: " << m_imageId;
	std::vector<std::string> channelNames;
    int channelIndex = 0;
    for (tinyxml2::XMLElement* xmlChannel = pixels->FirstChildElement("Channel");
       xmlChannel != nullptr;
       xmlChannel = xmlChannel->NextSiblingElement("Channel")) {   
      if (channelIndex < m_numChannels) {
          const tinyxml2::XMLAttribute* attribute = xmlChannel->FirstAttribute();
          while (attribute != nullptr) {
              const char* attrName = attribute->Name();
              const char* attrValue = attribute->Value();
              if (attrName != nullptr && attrValue != nullptr) {
                    if(strcmp(attrName, "Name") == 0) {
                        if(m_channelNames.empty()) {
                            m_channelNames.resize(m_numChannels);
                        }
                        m_channelNames[channelIndex] = attrValue;
                    }
                    if (strcmp(attrName, ChannelAttribute::Color) == 0) {
                        try {
                            setChannelAttribute(channelIndex, attrName,
                                ColorTools::rgbaInt32StringToHexARGB(attrValue));
                        } catch (const std::exception&) {
                            setChannelAttribute(channelIndex, attrName, attrValue);
                        }
                    } else {
                        setChannelAttribute(channelIndex, attrName, attrValue);
                    }
              }
              attribute = attribute->Next();
          }
      }
      ++channelIndex;
    }
	SLIDEIO_LOG(INFO) << "OTScene: Channel names initialized for image: " << m_imageId << " channels: " << m_channelNames;
}

std::string OTScene::getName() const {
    return m_imageName;
}

slideio::DataType OTScene::getChannelDataType(int channel) const {
    return m_dataType;
}

Resolution OTScene::getResolution() const {
    return m_resolution;
}

double OTScene::getMagnification() const {
    return m_magnification;
}

Compression OTScene::getCompression() const {
    return m_compression;
}

int OTScene::getNumZSlices() const {
    return m_numZSlices;
}

int OTScene::getNumTFrames() const {
    return m_numTFrames;
}

int OTScene::getNumTiffFiles() const {
    std::set<std::string> paths;
    for (const TiffData& tiffData : m_tiffData) {
        paths.insert(tiffData.getFilePath());
    }
    return static_cast<int>(paths.size());
}


cv::Rect OTScene::getRect() const {
    return {cv::Point(0, 0), m_imageSize};
}

int OTScene::findZoomLevel(double zoom) const {
    const cv::Rect sceneRect = getRect();
    const double sceneWidth = static_cast<double>(sceneRect.width);
    const auto& levels = m_levels;
    int index = Tools::findZoomLevel(zoom, (int)m_levels.size(),
                                     [&levels, sceneWidth](int index) {
                                         const auto& level = levels[index];
                                         return level.getScale();
                                     });
    return index;
}

int OTScene::getNumChannels() const {
    return m_numChannels;
}


int OTScene::getTileCount(void* userData) {
    const BlockInfo* blockInfo = static_cast<const BlockInfo*>(userData);
    return blockInfo->levelInfo->getTileCount();
}

bool OTScene::getTileRect(int tileIndex, cv::Rect& tileRect, void* userData) {
    const int tileCount = getTileCount(userData);
    if (tileIndex >= tileCount) {
        RAISE_RUNTIME_ERROR << "OMETIFF driver: invalid tile index: " << tileIndex << " of " << tileCount;
    }
    const BlockInfo* blockInfo = static_cast<const BlockInfo*>(userData);
    Rect rc = blockInfo->levelInfo->getTileRect(tileIndex);
	tileRect.x = rc.x;
	tileRect.y = rc.y;
	tileRect.width = rc.width;
	tileRect.height = rc.height;
    return true;
}

void OTScene::collectTiffDataIndices(std::vector<int> channelIndices, int zSliceIndex, int tFrameIndex,  std::vector<int>& tiffDataIndices) const {
    for (size_t index = 0; index < m_tiffData.size(); ++index) {
        const auto& tiffData = m_tiffData[index];
        for (int channel : channelIndices) {
            if (tiffData.isInRange(channel, zSliceIndex, tFrameIndex)) {
                tiffDataIndices.push_back(static_cast<int>(index));
            }
        }
    }
}

void OTScene::readResampledBlockChannelsEx(const cv::Rect& blockRect, const cv::Size& blockSize,
                                           const std::vector<int>& componentIndices, int zSliceIndex, int tFrameIndex,
                                           cv::OutputArray output) {
    const double zoomX = static_cast<double>(blockSize.width) / static_cast<double>(blockRect.width);
    const double zoomY = static_cast<double>(blockSize.height) / static_cast<double>(blockRect.height);
    const int zoomIndex = findZoomLevel(std::max(zoomX, zoomY));
    const LevelInfo& levelInfo = m_levels[zoomIndex];
    const double zoomDirX = static_cast<double>(levelInfo.getSize().width) / static_cast<double>(m_imageSize.width);
    const double zoomDirY = static_cast<double>(levelInfo.getSize().height) / static_cast<double>(m_imageSize.height);
    cv::Rect levelRect;
    Tools::scaleRect(blockRect, zoomDirX, zoomDirY, levelRect);
    readResampledLevelBlockChannelsEx(zoomIndex, levelRect, blockSize, componentIndices,
                                      zSliceIndex, tFrameIndex, output);
}

void OTScene::readResampledLevelBlockChannelsEx(int level, const cv::Rect& levelRect,
                                                const cv::Size& blockSize,
                                                const std::vector<int>& componentIndices,
                                                int zSliceIndex, int tFrameIndex, cv::OutputArray output) {
    auto borrow = acquireContext();
    validateLevel(level);
    auto channelIndices = Tools::completeChannelList(componentIndices, m_numChannels);
    const LevelInfo& levelInfo = m_levels[level];
    BlockInfo blockInfo = {&levelInfo, zSliceIndex, tFrameIndex, {}, &borrow.as<OTReadContext>()};
    collectTiffDataIndices(channelIndices, zSliceIndex, tFrameIndex, blockInfo.tiffDataIndices);
    TileComposer::composeRect(this, channelIndices, levelRect, blockSize, output, (void*)&blockInfo);
}

std::string OTScene::getFilePath() const {
    return m_filePath;
}

bool OTScene::readTile(int tileIndex, const std::vector<int>& channelIndices, cv::OutputArray tileRaster,
                       void* userData) {
    const BlockInfo* blockInfo = static_cast<const BlockInfo*>(userData);
	const int zSlice = blockInfo->zSliceIndex;
	const int tFrame = blockInfo->tFrameIndex;
    const int tileCount = getTileCount(userData);
    const int zoomLevel = blockInfo->levelInfo->getLevel();
    if (tileIndex >= tileCount) {
        RAISE_RUNTIME_ERROR << "OMETIFF driver: invalid tile index: " << tileIndex << " of " << tileCount;
    }
	std::vector<cv::Mat> channelRasters(channelIndices.size());
	TIFFFiles& files = blockInfo->context->files;
	for (int index : blockInfo->tiffDataIndices) {
		const auto& tiffData = m_tiffData[index];
		tiffData.readTile(channelIndices, zSlice, tFrame, zoomLevel, tileIndex, files, channelRasters);
	}
    int channel = 0;
	for (const cv::Mat& channelRaster : channelRasters) {
		if (channelRaster.empty()) {
			RAISE_RUNTIME_ERROR << "OMETIFF driver: empty raster for tile index: "
				<< tileIndex << " channel: " << channelIndices[channel];
		}
        ++channel;
	}
	// A tiled directory is read a whole TIFF tile at a time, but on a level of a single
	// tile getTileRect returns the level itself, which can be smaller than the tile.
	// TileComposer resizes the raster to the tile rectangle, so the padding is cropped
	// here; otherwise the whole tile would be stretched onto the level. On a level of
	// several tiles the rectangle is the tile, and the crop takes everything.
	if (!channelRasters.empty()) {
		cv::Rect tileRect;
		getTileRect(tileIndex, tileRect, userData);
		const cv::Rect part(0, 0,
			std::min(tileRect.width, channelRasters.front().cols),
			std::min(tileRect.height, channelRasters.front().rows));
		for (cv::Mat& channelRaster : channelRasters) {
			channelRaster = channelRaster(part);
		}
	}
	cv::merge(channelRasters, tileRaster);
    return true;
}

void OTScene::initializeBlock(const cv::Size& blockSize, const std::vector<int>& channelIndices,
                              cv::OutputArray output) {
    initializeSceneBlock(blockSize, channelIndices, output);
}

std::string OTScene::getChannelName(int channel) const {
    return m_channelNames.empty() ? "" : m_channelNames[channel];
}

int OTScene::getChannelSignificantBits(int channelIndex) const {
    if (channelIndex < 0 || channelIndex >= m_numChannels) {
        return 0;
    }
    // SignificantBits sits on Pixels, not on Channel, so every channel of a
    // scene shares it.
    return m_significantBits;
}

double OTScene::getPlaneTimestamp(int tFrame, int channel, int zSlice) const {
    if (m_planeTimestamps.empty()) {
        return 0.;
    }
    if (tFrame < 0 || tFrame >= m_numTFrames || channel < 0 || channel >= m_numChannels
        || zSlice < 0 || zSlice >= m_numZSlices) {
        return 0.;
    }
    // One plane covers SamplesPerPixel channels, so the samples of an
    // interleaved pixel share the time of the plane holding them.
    const int planeChannels = m_numChannels / m_samplesPerPixel;
    const int planeChannel = channel / m_samplesPerPixel;
    const size_t index =
        (static_cast<size_t>(tFrame) * m_numZSlices + zSlice) * planeChannels + planeChannel;
    return m_planeTimestamps[index];
}

void OTScene::initializePlaneTimes(tinyxml2::XMLElement* pixels) {
    const tinyxml2::XMLElement* acquired = m_imageXml->FirstChildElement("AcquisitionDate");
    if (acquired != nullptr && acquired->GetText() != nullptr) {
        if (const auto epoch = OTTools::parseAcquisitionDate(acquired->GetText())) {
            m_acquisitionTime = *epoch;
            m_hasAcquisitionTime = true;
        }
        else {
            SLIDEIO_LOG(WARNING) << "OTScene: unreadable AcquisitionDate '"
                << acquired->GetText() << "' for image " << m_imageId;
        }
    }

    // A Plane element is one IFD, so for interleaved samples one plane covers
    // SamplesPerPixel of the channels m_numChannels counts.
    if (!m_tiffData.empty()) {
        const int samples = m_tiffData.front().getTiffDirectory(0).channels;
        if (samples > 0 && m_numChannels % samples == 0) {
            m_samplesPerPixel = samples;
        }
    }
    const int planeChannels = m_numChannels / m_samplesPerPixel;
    auto deltas = OTTools::collectPlaneTimestamps(pixels, m_numTFrames, planeChannels,
                                                  m_numZSlices);
    if (!deltas) {
        return;
    }
    const double earliest = *std::min_element(deltas->begin(), deltas->end());
    if (m_hasAcquisitionTime && earliest >= 0.) {
        // The file states the origin the offsets are measured from, and they do
        // not precede it, so they are reported as recorded and
        // getAcquisitionTime() + getPlaneTimestamp() is the plane's absolute time.
        m_planeTimestamps = std::move(*deltas);
        return;
    }
    if (m_hasAcquisitionTime) {
        // The recorded origin is later than the first plane, which
        // CVScene::getPlaneTimestamp() forbids. Rebasing keeps the timestamps
        // non-negative, but the two getters would no longer add up, so the
        // acquisition time is dropped rather than left to mislead.
        SLIDEIO_LOG(WARNING) << "OTScene: image " << m_imageId
            << " states a plane earlier than its AcquisitionDate; reporting the"
               " times relative to the earliest plane and no acquisition time";
        m_acquisitionTime = 0;
        m_hasAcquisitionTime = false;
    }
    // No recorded origin: the earliest plane is the origin, per the contract.
    for (double& value : *deltas) {
        value -= earliest;
    }
    m_planeTimestamps = std::move(*deltas);
}
