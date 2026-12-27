// This file is part of slideio project.
// It is subject to the license terms in the LICENSE file found in the top-level directory
// of this distribution and at http://slideio.com/license.html.
//
#include "slideio/imagetools/tifftools.hpp"
#include "slideio/imagetools/imagetools.hpp"
#include "slideio/imagetools/icctransform.hpp"
#include "slideio/core/tools/cvtools.hpp"
#include "slideio/imagetools/libtiff.hpp"
#include "slideio/imagetools/tiffmessagehandler.hpp"
#include "slideio/core/log.hpp"
#include "slideio/core/tools/endian.hpp"
#include "slideio/core/tools/tools.hpp"
#include <opencv2/core.hpp>
#include <cstring>
#include <filesystem>
#include <iomanip>

#include "tiffkeeper.hpp"

using namespace slideio;

static DataType dataTypeFromTIFFDataType(libtiff::TIFFDataType dt) {
    switch (dt) {
    case libtiff::TIFF_NOTYPE:
        return DataType::DT_None;
    case libtiff::TIFF_LONG8:
    case libtiff::TIFF_BYTE:
        return DataType::DT_Byte;
    case libtiff::TIFF_ASCII:
        return DataType::DT_None;
    case libtiff::TIFF_SHORT:
        return DataType::DT_UInt16;
    case libtiff::TIFF_SLONG8:
    case libtiff::TIFF_SBYTE:
        return DataType::DT_Int8;
    case libtiff::TIFF_UNDEFINED:
        return DataType::DT_Unknown;
    case libtiff::TIFF_SSHORT:
        return DataType::DT_Int16;
    case libtiff::TIFF_SRATIONAL:
        return DataType::DT_Unknown;
    case libtiff::TIFF_FLOAT:
        return DataType::DT_Float32;
    case libtiff::TIFF_DOUBLE:
        return DataType::DT_Float64;
    case libtiff::TIFF_IFD:
    case libtiff::TIFF_RATIONAL:
    case libtiff::TIFF_IFD8:
    default: ;
        RAISE_RUNTIME_ERROR << "Invalid tiff data type " << dt;
    }
}

libtiff::TIFFDataType TIFFDataTypeFromDataType(DataType dt) {
    switch (dt) {
    case DataType::DT_None:
        return libtiff::TIFF_NOTYPE;
    case DataType::DT_Byte:
        return libtiff::TIFF_BYTE;
    case DataType::DT_UInt16:
        return libtiff::TIFF_SHORT;
    case DataType::DT_Int8:
        return libtiff::TIFF_SBYTE;
    case DataType::DT_Unknown:
        return libtiff::TIFF_UNDEFINED;
    case DataType::DT_Int16:
        return libtiff::TIFF_SSHORT;
    case DataType::DT_Float32:
        return libtiff::TIFF_FLOAT;
    case DataType::DT_Float64:
        return libtiff::TIFF_DOUBLE;
    default:
        RAISE_RUNTIME_ERROR << "Invalid data type: " << dt;
    }
}

static Compression compressTiffToSlideio(int tiffCompression) {
    Compression compression = Compression::Unknown;
    switch (tiffCompression) {
    case 0x1:
        compression = Compression::Uncompressed;
        break;
    case 0x2:
        compression = Compression::HuffmanRL;
        break;
    case 0x3:
        compression = Compression::CCITT_T4;
        break;
    case 0x4:
        compression = Compression::CCITT_T6;
        break;
    case 0x5:
        compression = Compression::LZW;
        break;
    case 0x6:
        compression = Compression::JpegOld;
        break;
    case 0x7:
        compression = Compression::Jpeg;
        break;
    case 0x8:
        compression = Compression::Zlib;
        break;
    case 0x9:
        compression = Compression::JBIG85;
        break;
    case 0xa:
        compression = Compression::JBIG43;
        break;
    case 0x7ffe:
        compression = Compression::NextRLE;
        break;
    case 0x8005:
        compression = Compression::PackBits;
        break;
    case 0x8029:
        compression = Compression::ThunderScanRLE;
        break;
    case 0x807f:
        compression = Compression::RasterPadding;
        break;
    case 0x8080:
        compression = Compression::RLE_LW;
        break;
    case 0x8081:
        compression = Compression::RLE_HC;
        break;
    case 0x8082:
        compression = Compression::RLE_BL;
        break;
    case 0x80b2:
        compression = Compression::PKZIP;
        break;
    case 0x80b3:
        compression = Compression::KodakDCS;
        break;
    case 0x8765:
        compression = Compression::JBIG;
        break;
    case 0x8798:
    case 0x80ED:
    case 0x80EB:
    case 0x80EA:
        compression = Compression::Jpeg2000;
        break;
    case 0x8799:
        compression = Compression::NikonNEF;
        break;
    case 0x879b:
        compression = Compression::JBIG2;
        break;
    default:
        RAISE_RUNTIME_ERROR << "Invalid compression type: " << tiffCompression;
    }
    return compression;
}

int compressSlideioToTiff(Compression compression) {
    int tiffCompression = -1;
    switch (compression) {
    case Compression::Uncompressed:
        tiffCompression = 0x1;
        break;
    case Compression::HuffmanRL:
        tiffCompression = 0x2;
        break;
    case Compression::CCITT_T4:
        tiffCompression = 0x3;
        break;
    case Compression::CCITT_T6:
        tiffCompression = 0x4;
        break;
    case Compression::LZW:
        tiffCompression = 0x5;
        break;
    case Compression::JpegOld:
        tiffCompression = 0x6;
        break;
    case Compression::Jpeg:
        tiffCompression = 0x7;
        break;
    case Compression::Zlib:
        tiffCompression = 0x8;
        break;
    case Compression::JBIG85:
        tiffCompression = 0x9;
        break;
    case Compression::JBIG43:
        tiffCompression = 0xa;
        break;
    case Compression::NextRLE:
        tiffCompression = 0x7ffe;
        break;
    case Compression::PackBits:
        tiffCompression = 0x8005;
        break;
    case Compression::ThunderScanRLE:
        tiffCompression = 0x8029;
        break;
    case Compression::RasterPadding:
        tiffCompression = 0x807f;
        break;
    case Compression::RLE_LW:
        tiffCompression = 0x8080;
        break;
    case Compression::RLE_HC:
        tiffCompression = 0x8081;
        break;
    case Compression::RLE_BL:
        tiffCompression = 0x8082;
        break;
    case Compression::PKZIP:
        tiffCompression = 0x80b2;
        break;
    case Compression::KodakDCS:
        tiffCompression = 0x80b3;
        break;
    case Compression::JBIG:
        tiffCompression = 0x8765;
        break;
    case Compression::Jpeg2000:
        //tiffCompression = 0x8798;
        tiffCompression = 33005;
        break;
    case Compression::NikonNEF:
        tiffCompression = 0x8799;
        break;
    case Compression::JBIG2:
        tiffCompression = 0x879b;
        break;
    default:
        RAISE_RUNTIME_ERROR << "Invalid compression type: " << compression;
    }
    return tiffCompression;
}


std::ostream& operator<<(std::ostream& os, const std::vector<TiffDirectory>& dirs) {
    os << "---Tiff directories. Size:" << dirs.size() << std::endl;
    std::vector<TiffDirectory>::const_iterator iDir;
    for (iDir = dirs.begin(); iDir != dirs.end(); ++iDir) {
        auto& dir = *iDir;
        os << dir;
    }
    return os;
}

static void printIccProfile(std::ostream& os, const std::vector<uint8_t>& iccProfile, const std::string& pad) {
    if (iccProfile.empty()) {
        os << "\n" << pad << "  iccProfile: none";
        return;
    }
    os << "\n" << pad << "  iccProfile: " << iccProfile.size() << " bytes";
    // describe() reports present=false for bytes that do not parse instead of
    // throwing, so a corrupt profile costs one line of the dump, not the dump.
    const ColorProfileInfo info = IccTransform::describe(ColorProfile(iccProfile));
    if (!info.present) {
        os << " (not a parseable ICC profile)";
        return;
    }
    const std::string subPad = pad + "  ";
    os << "\n" << subPad << "  description: " << info.description
        << "\n" << subPad << "  version: " << info.version
        << "\n" << subPad << "  dataSpace: " << info.dataSpace
        << "\n" << subPad << "  connectionSpace: " << info.connectionSpace
        << "\n" << subPad << "  intent: " << info.intent;
    if (!info.manufacturer.empty()) {
        os << "\n" << subPad << "  manufacturer: " << info.manufacturer;
    }
    if (!info.model.empty()) {
        os << "\n" << subPad << "  model: " << info.model;
    }
    os << "\n" << subPad << "  whitePoint: {" << info.whitePoint[0] << ", "
        << info.whitePoint[1] << ", " << info.whitePoint[2] << "}";
}

static std::ostream& printDir(std::ostream& os, const TiffDirectory& dir, const std::string& pad) {
    os << "\n" << pad << "------------- TIFF Directory " << dir.dirIndex << " -------------------------------"
        << "\n" << pad << "  width: " << dir.width
        << "\n" << pad << "  height: " << dir.height
        << "\n" << pad << "  tiled: " << (dir.tiled ? "true" : "false")
        << "\n" << pad << "  tileWidth: " << dir.tileWidth
        << "\n" << pad << "  tileHeight: " << dir.tileHeight
        << "\n" << pad << "  channels: " << dir.channels
        << "\n" << pad << "  bitsPerSample: " << dir.bitsPerSample
        << "\n" << pad << "  photometric: " << dir.photometric
        << "\n" << pad << "  YCbCrSubsampling: [" << dir.YCbCrSubsampling[0] << ", " << dir.YCbCrSubsampling[1] << "]"
        << "\n" << pad << "  compression: " << dir.compression
        << "\n" << pad << "  slideioCompression: " << dir.slideioCompression
        << "\n" << pad << "  dirIndex: " << dir.dirIndex
        << "\n" << pad << "  offset: " << dir.offset
        << "\n" << pad << "  description: " << dir.description
        << "\n" << pad << "  res: {" << dir.res.x << ", " << dir.res.y << "}"
        << "\n" << pad << "  position: {" << dir.position.x << ", " << dir.position.y << "}"
        << "\n" << pad << "  interleaved: " << (dir.interleaved ? "true" : "false")
        << "\n" << pad << "  rowsPerStrip: " << dir.rowsPerStrip
        << "\n" << pad << "  dataType: " << dir.dataType
        << "\n" << pad << "  stripSize: " << dir.stripSize
        << "\n" << pad << "  compressionQuality: " << dir.compressionQuality
        << "\n" << pad << "  byteOffset: " << dir.byteOffset
        << "\n" << pad << "  subFileType: " << dir.subFileType
        << "\n" << pad << "  software: " << dir.software
        << "\n" << pad << "  dateTime: " << dir.dateTime;
    printIccProfile(os, dir.iccProfile, pad);
    os << "\n" << pad << "  number of subdirectories: " << dir.subdirectories.size();
	std::string subPad = pad + "    ";
    if (!dir.subdirectories.empty()) {
        os << "\n" << pad << "  subdirectories (";
        for (size_t subDirIndex = 0; subDirIndex < dir.subdirectories.size(); ++subDirIndex) {
            os << "\n" << pad << ".........Sub-directory:" << subDirIndex << " .............." << std::endl;
            printDir(os, dir.subdirectories[subDirIndex], subPad );
            os << "\n" << pad << ".........End of Sub-directory:" << subDirIndex << " .............." << std::endl;
        }
    }
    os << "\n" << pad << "------------- End of TIFF Directory " << dir.dirIndex << " ------------------------";
    return os;

}

std::ostream& slideio::operator<<(std::ostream& os, const TiffDirectory& dir) {
    return printDir(os,dir, "");
}

libtiff::TIFF* TiffTools::openTiffFile(const std::string& path, bool readOnly) {
    namespace fs = std::filesystem;
    // The handlers used to be installed by TIFFKeeper, per object. They are now
    // installed once, and this is the single funnel every TIFF-family driver
    // opens through, so installing them here is what keeps libtiff diagnostics
    // routed to the log for a caller that never went through openSlide():
    // ImageDriverManager::initialize() is the only other call site, and a test
    // binary or a C++ embedder using SVSImageDriver (or TiffTools) directly
    // never reaches it -- libtiff would then print raw warnings to stderr. The
    // function is call_once-guarded and idempotent, so the per-open cost is one
    // atomic load.
    installTiffMessageHandlers();
    libtiff::TIFF* hfile(nullptr);
#if defined(WIN32)
    std::wstring wsPath = Tools::toWstring(path);
    fs::path filePath(wsPath);
    if (readOnly && !fs::exists(wsPath)) {
        RAISE_RUNTIME_ERROR << "File " << path << " does not exist";
    }
    hfile = libtiff::TIFFOpenW(wsPath.c_str(), readOnly ? "r" : "w8");
#else
    fs::path filePath(path);
    if (readOnly && !fs::exists(filePath)) {
        RAISE_RUNTIME_ERROR << "File " << path << " does not exist";
    }
    hfile = libtiff::TIFFOpen(path.c_str(), readOnly ? "r" : "w8");
#endif
    if (!hfile) {
        RAISE_RUNTIME_ERROR << "Cannot open file " << path << " for " << (readOnly ? "reading" : "writing.");
    }
    SLIDEIO_LOG(INFO) << "File " << path << " successfully opened for " << (readOnly ? "reading" : "writing");
    return hfile;
}

void TiffTools::closeTiffFile(libtiff::TIFF* file) {
    if (file)
        libtiff::TIFFClose(file);
}


static DataType retrieveTiffDataType(libtiff::TIFF* tiff) {
    uint16_t bitsPerSample = 0;
    uint16_t sampleFormat = 0;

    DataType dataType = DataType::DT_Unknown;
    if (!libtiff::TIFFGetField(tiff, TIFFTAG_BITSPERSAMPLE, &bitsPerSample)) {
        RAISE_RUNTIME_ERROR << "Cannot retrieve bits per sample from tiff image";
    }
    if (!libtiff::TIFFGetField(tiff, TIFFTAG_SAMPLEFORMAT, &sampleFormat)) {
        sampleFormat = SAMPLEFORMAT_UINT;
    }

    if (bitsPerSample == 8) {
        if (sampleFormat == SAMPLEFORMAT_UINT) {
            dataType = DataType::DT_Byte;
        }
        else if (sampleFormat == SAMPLEFORMAT_INT) {
            dataType = DataType::DT_Int8;
        }
        else {
            RAISE_RUNTIME_ERROR << "Unsupported sample format for 8bit images: " << sampleFormat;
        }
    }
    else if (bitsPerSample == 16) {
        if (sampleFormat == SAMPLEFORMAT_UINT) {
            dataType = DataType::DT_UInt16;
        }
        else if (sampleFormat == SAMPLEFORMAT_INT) {
            dataType = DataType::DT_Int16;
        }
        else if (sampleFormat == SAMPLEFORMAT_IEEEFP) {
            dataType = DataType::DT_Float16;
        }
        else {
            RAISE_RUNTIME_ERROR << "Unsupported sample format for 16bit images: " << sampleFormat;
        }
    }
    else if (bitsPerSample == 32) {
        if (sampleFormat == SAMPLEFORMAT_INT) {
            dataType = DataType::DT_Int32;
        }
        else if (sampleFormat == SAMPLEFORMAT_IEEEFP) {
            dataType = DataType::DT_Float32;
        }
        else {
            RAISE_RUNTIME_ERROR << "Unsupported sample format for 32bit images: " << sampleFormat;
        }
    }
    else if (bitsPerSample == 64) {
        if (sampleFormat == SAMPLEFORMAT_IEEEFP) {
            dataType = DataType::DT_Float64;
        }
        else {
            RAISE_RUNTIME_ERROR << "Unsupported sample format for 64bit images: " << sampleFormat;
        }
    }
    else {
        RAISE_RUNTIME_ERROR << "Unsupported bits per sample: " << bitsPerSample;
    }
    return dataType;
}

static void setTiffDataType(libtiff::TIFF* tiff, DataType dataType) {
    int sampleFormat = 0;
    int bitsPerSample = 0;

    switch (dataType) {
    case DataType::DT_Byte:
        sampleFormat = SAMPLEFORMAT_UINT;
        bitsPerSample = 8;
        break;
    case DataType::DT_Int8:
        sampleFormat = SAMPLEFORMAT_INT;
        bitsPerSample = 8;
        break;
    case DataType::DT_UInt16:
        sampleFormat = SAMPLEFORMAT_UINT;
        bitsPerSample = 16;
        break;
    case DataType::DT_Int16:
        sampleFormat = SAMPLEFORMAT_INT;
        bitsPerSample = 16;
        break;
    case DataType::DT_Float16:
        sampleFormat = SAMPLEFORMAT_IEEEFP;
        bitsPerSample = 16;
        break;
    case DataType::DT_Int32:
        sampleFormat = SAMPLEFORMAT_INT;
        bitsPerSample = 32;
        break;
    case DataType::DT_Float32:
        sampleFormat = SAMPLEFORMAT_IEEEFP;
        bitsPerSample = 32;
        break;
    case DataType::DT_Float64:
        sampleFormat = SAMPLEFORMAT_IEEEFP;
        bitsPerSample = 64;
        break;
    default:
        RAISE_RUNTIME_ERROR << "Unsupported data type: " << dataType;
        return;
    }
    // Set the TIFF tags
    TIFFSetField(tiff, TIFFTAG_SAMPLEFORMAT, sampleFormat);
    TIFFSetField(tiff, TIFFTAG_BITSPERSAMPLE, bitsPerSample);
}

void TiffTools::setCurrentDirectory(libtiff::TIFF* tiff, int dirIndex, int64_t dirOffset) {
    if (dirOffset < 0 || dirIndex < 0) {
        RAISE_RUNTIME_ERROR << "Invalid directory index or offset: ("
            << dirIndex << ","
            << dirOffset << ")";
    }
    if (tiff == nullptr) {
        RAISE_RUNTIME_ERROR << "Invalid TIFF file handle";
    }

    if (dirOffset > 0) {
        libtiff::TIFFSetSubDirectory(tiff, dirOffset);
    }
    else if (dirIndex == 0) {
        libtiff::TIFFSetDirectory(tiff, 0);
    }
    else if (dirIndex > 0 && libtiff::TIFFCurrentDirectory(tiff) != dirIndex) {
        libtiff::TIFFSetDirectory(tiff, (short)dirIndex);
    }
    // Check if the directory was set correctly
    if (dirOffset > 0) {
        uint64_t offset = libtiff::TIFFCurrentDirOffset(tiff);
        if (offset != dirOffset) {
            RAISE_RUNTIME_ERROR << "Failed to set TIFF directory to offset " << dirOffset
                << ", current offset is " << offset;
        }
    }
    else if (dirIndex > 0) {
        auto di = libtiff::TIFFCurrentDirectory(tiff);
        if (di != dirIndex) {
            RAISE_RUNTIME_ERROR << "Failed to set TIFF directory to index " << dirIndex
                << ", current offset is " << di;
        }
    }
}

void TiffTools::scanTiffDirTags(libtiff::TIFF* tiff, int dirIndex, int64_t dirOffset, TiffDirectory& dir) {
    setCurrentDirectory(tiff, dirIndex, dirOffset);

    dir.dirIndex = dirIndex;
    dir.offset = dirOffset;
    dir.compressionQuality = 0;

    char *description(nullptr), *software(nullptr);
    uint16_t dirchnls(0), dirbits(0);
    uint16_t compress(0);
    uint16_t planar_config(0);
    uint32_t width(0), height(0), tile_width(0), tile_height(0);
    // Absent in some writers (Pillow's greyscale TIFFs); the TIFF default is 1.
    libtiff::TIFFGetFieldDefaulted(tiff, TIFFTAG_SAMPLESPERPIXEL, &dirchnls);
    libtiff::TIFFGetField(tiff, TIFFTAG_BITSPERSAMPLE, &dirbits);
    libtiff::TIFFGetField(tiff, TIFFTAG_COMPRESSION, &compress);
    libtiff::TIFFGetField(tiff, TIFFTAG_IMAGEWIDTH, &width);
    libtiff::TIFFGetField(tiff, TIFFTAG_IMAGELENGTH, &height);
    libtiff::TIFFGetField(tiff,TIFFTAG_TILEWIDTH, &tile_width);
    libtiff::TIFFGetField(tiff,TIFFTAG_TILELENGTH, &tile_height);
    libtiff::TIFFGetField(tiff, TIFFTAG_IMAGEDESCRIPTION, &description);
    libtiff::TIFFGetField(tiff, TIFFTAG_SOFTWARE, &software);
    libtiff::TIFFGetField(tiff, TIFFTAG_PLANARCONFIG, &planar_config);
    libtiff::TIFFGetField(tiff, TIFFTAG_SUBFILETYPE, &dir.subFileType);
    float resx(0), resy(0);
    uint16_t units(0);
    libtiff::TIFFGetField(tiff, TIFFTAG_XRESOLUTION, &resx);
    libtiff::TIFFGetField(tiff, TIFFTAG_YRESOLUTION, &resy);
    // Defaulted, not plain: TIFF 6.0 defines the default ResolutionUnit as the
    // inch, so a file that states XResolution and omits the unit tag is in
    // dots per inch. Plain TIFFGetField leaves units at 0 for an absent tag,
    // which is indistinguishable from an explicit RESUNIT_NONE.
    libtiff::TIFFGetFieldDefaulted(tiff, TIFFTAG_RESOLUTIONUNIT, &units);
    dir.interleaved = planar_config == PLANARCONFIG_CONTIG;
    float posx(0), posy(0);
    libtiff::TIFFGetField(tiff, TIFFTAG_XPOSITION, &posx);
    libtiff::TIFFGetField(tiff, TIFFTAG_YPOSITION, &posy);
    int32_t rowsPerStripe(0);
    libtiff::TIFFGetField(tiff, TIFFTAG_ROWSPERSTRIP, &rowsPerStripe);
    int32_t compressionQuality = 0;
    libtiff::TIFFGetField(tiff, TIFFTAG_JPEGQUALITY, &compressionQuality);
    uint16_t ph(0);
    libtiff::TIFFGetField(tiff, TIFFTAG_PHOTOMETRIC, &ph);
    dir.photometric = ph;
    dir.stripSize = (int)libtiff::TIFFStripSize(tiff);
    dir.dataType = retrieveTiffDataType(tiff);
    uint16_t YCbCrSubsampling[2] = {2, 2};
    libtiff::TIFFGetField(tiff, TIFFTAG_YCBCRSUBSAMPLING, &YCbCrSubsampling[0], &YCbCrSubsampling[1]);
    dir.YCbCrSubsampling[0] = YCbCrSubsampling[0];
    dir.YCbCrSubsampling[1] = YCbCrSubsampling[1];

    char* dateTime(nullptr);
    if (libtiff::TIFFGetField(tiff, TIFFTAG_DATETIME, &dateTime) && dateTime) {
        dir.dateTime = dateTime;
    }
    else {
        // Cleared rather than left alone: TiffDirectory is a plain value type
        // callers may rescan into, and a stale date would be reported as this
        // directory's. The description and software strings above predate that
        // rule and still carry it.
        dir.dateTime.clear();
    }

    uint32_t iccSize = 0;
    void* iccData = nullptr;
    if (libtiff::TIFFGetField(tiff, TIFFTAG_ICCPROFILE, &iccSize, &iccData) && iccData && iccSize > 0) {
        const uint8_t* bytes = static_cast<const uint8_t*>(iccData);
        dir.iccProfile.assign(bytes, bytes + iccSize);
    }
    else {
        dir.iccProfile.clear();
    }

    if (units == RESUNIT_INCH && resx > 0 && resy > 0) {
        dir.res.x = 0.0254 / resx;
        dir.res.y = 0.0254 / resy;
    }
    else if (units == RESUNIT_CENTIMETER && resx > 0 && resy > 0) {
        dir.res.x = 0.01 / resx;
        dir.res.y = 0.01 / resy;
    }
    else {
        // RESUNIT_NONE (no absolute unit), or no XResolution: the size of a
        // pixel is unknown, and the raw value is not a length.
        dir.res.x = 0.;
        dir.res.y = 0.;
    }
    dir.position = {posx, posy};
    bool tiled = libtiff::TIFFIsTiled(tiff);
    if (description)
        dir.description = description;
    if (software)
        dir.software = software;
    dir.bitsPerSample = dirbits;
    dir.channels = dirchnls;
    dir.height = height;
    dir.width = width;
    dir.tileHeight = tile_height;
    dir.tileWidth = tile_width;
    dir.tiled = tiled;
    dir.compression = compress;
    dir.rowsPerStrip = rowsPerStripe;
    dir.slideioCompression = compressTiffToSlideio(compress);
    dir.compressionQuality = compressionQuality;
    dir.byteOffset = libtiff::TIFFCurrentDirOffset(tiff);
}

void TiffTools::scanTiffDir(libtiff::TIFF* tiff, int dirIndex, int64_t dirOffset, TiffDirectory& dir) {
    if (libtiff::TIFFCurrentDirectory(tiff) != dirIndex) {
        if (libtiff::TIFFSetDirectory(tiff, (short)dirIndex) == 0) {
            RAISE_RUNTIME_ERROR << "Cannot set tiff directory " << dirIndex;
        }
    }
    if (dirOffset > 0) {
        if (libtiff::TIFFSetSubDirectory(tiff, dirOffset) == 0) {
            RAISE_RUNTIME_ERROR << "Cannot set tiff subdirectory: "
                << dirIndex << "(" << dirOffset << ")";
        }
    }

    dir.dirIndex = dirIndex;
    dir.offset = dirOffset;

    scanTiffDirTags(tiff, dirIndex, dirOffset, dir);
    dir.offset = 0;
    long subdirs(0);
    int64* offsets_raw(nullptr);
    if (libtiff::TIFFGetField(tiff, TIFFTAG_SUBIFD, &subdirs, &offsets_raw)) {
        std::vector<int64> offsets(offsets_raw, offsets_raw + subdirs);
        if (subdirs > 0) {
            dir.subdirectories.resize(subdirs);
        }
        for (int subdir = 0; subdir < subdirs; subdir++) {
            if (libtiff::TIFFSetSubDirectory(tiff, offsets[subdir])) {
                scanTiffDirTags(tiff, dirIndex, offsets[subdir], dir.subdirectories[subdir]);
            }
        }
    }
}

void TiffTools::scanFile(libtiff::TIFF* tiff, std::vector<TiffDirectory>& directories) {
    int dirs = libtiff::TIFFNumberOfDirectories(tiff);
    directories.resize(dirs);
    for (int dir = 0; dir < dirs; dir++) {
        directories[dir].dirIndex = dir;
        scanTiffDir(tiff, dir, 0, directories[dir]);
    }
}

void TiffTools::scanFile(const std::string& filePath, std::vector<TiffDirectory>& directories) {
    libtiff::TIFF* file(nullptr);
    try {
        file = openTiffFile(filePath);
        if (file == nullptr)
            throw std::runtime_error(std::string("TiffTools: cannot open tiff file") + filePath);
        scanFile(file, directories);
    }
    catch (std::exception& ex) {
        if (file)
            closeTiffFile(file);
        throw ex;
    }
    if (file)
        closeTiffFile(file);
}

void TiffTools::readNotRGBStripedDir(libtiff::TIFF* file, const TiffDirectory& dir, cv::_OutputArray output) {
    std::vector<uint8_t> rgbaRaster(4 * dir.rowsPerStrip * dir.width);

    int buff_size = dir.width * dir.height * dir.channels * Tools::dataTypeSize(dir.dataType);
    cv::Size sizeImage = {dir.width, dir.height};
    DataType dt = dir.dataType;
    output.create(sizeImage, CV_MAKETYPE(CVTools::toOpencvType(dt), dir.channels));
    cv::Mat imageRaster = output.getMat();
    setCurrentDirectory(file, dir);
    if (dir.offset > 0) {
        libtiff::TIFFSetSubDirectory(file, dir.offset);
    }
    uint8_t* buffBegin = imageRaster.data;
    int stripBuffSize = dir.stripSize;
    const int imageWidth3 = dir.width * 3;
    const int imageWidth4 = dir.width * 4;

    for (int strip = 0, row = 0; row < dir.height; strip++, row += dir.rowsPerStrip, buffBegin += stripBuffSize) {
        if ((strip + stripBuffSize) > buff_size)
            stripBuffSize = buff_size - strip;

        int stripeRows = dir.rowsPerStrip;
        if (row + stripeRows > dir.height) {
            stripeRows = dir.height - row;
        }

        int read = libtiff::TIFFReadRGBAStrip(file, row, (uint32_t*)rgbaRaster.data());
        if (read != 1) {
            throw std::runtime_error("TiffTools: Error by reading of tif strip");
        }
        uint8_t* lineBegin = buffBegin;
        uint8_t* stripeLineBegin = rgbaRaster.data();
        for (int stripeRow = 0; stripeRow < stripeRows; ++stripeRow) {
            uint8_t* pixelBegin = lineBegin;
            uint8_t* stripePixelBegin = stripeLineBegin;
            for (int column = 0; column < dir.width; ++column, pixelBegin += 3, stripePixelBegin += 4) {
                memcpy(pixelBegin, stripePixelBegin, 3);
            }
            lineBegin += imageWidth3;
            stripeLineBegin += imageWidth4;
        }
    }
}

void TiffTools::readRegularStripedDir(libtiff::TIFF* file, const TiffDirectory& dir, cv::OutputArray output) {
    int buff_size = dir.width * dir.height * dir.channels * Tools::dataTypeSize(dir.dataType);
    cv::Size sizeImage = {dir.width, dir.height};
    DataType dt = dir.dataType;
    output.create(sizeImage, CV_MAKETYPE(CVTools::toOpencvType(dt), dir.channels));
    cv::Mat imageRaster = output.getMat();
    setCurrentDirectory(file, dir);
    uint8_t* buffBegin = imageRaster.data;
    int stripBuffSize = dir.stripSize;

    for (int strip = 0, row = 0; row < dir.height; strip++, row += dir.rowsPerStrip, buffBegin += stripBuffSize) {
        if ((strip + stripBuffSize) > buff_size)
            stripBuffSize = buff_size - strip;

        int read = (int)libtiff::TIFFReadEncodedStrip(file, strip, buffBegin, stripBuffSize);
        if (read <= 0) {
            throw std::runtime_error("TiffTools: Error by reading of tif strip");
        }
    }
    return;
}

void TiffTools::readPlanarStripedDir(libtiff::TIFF* file, const TiffDirectory& dir, cv::OutputArray output) {
    int buff_size = dir.width * dir.height * Tools::dataTypeSize(dir.dataType);
    cv::Size sizeImage = {dir.width, dir.height};
    DataType dt = dir.dataType;
    output.create(sizeImage, CV_MAKETYPE(CVTools::toOpencvType(dt), dir.channels));
    cv::Mat imageRaster = output.getMat();
    setCurrentDirectory(file, dir);
    int stripBuffSize = dir.stripSize;
    std::vector<cv::Mat> channelRasters(dir.channels);
    int strip = 0;
    for (int channel = 0; channel < dir.channels; ++channel) {
        channelRasters[channel].create(sizeImage, CV_MAKETYPE(CVTools::toOpencvType(dt), 1));
        uint8_t* buffBegin = channelRasters[channel].data;
        for (int row = 0; row < dir.height; strip++, row += dir.rowsPerStrip, buffBegin += stripBuffSize) {
            int read = (int)libtiff::TIFFReadEncodedStrip(file, strip, buffBegin, stripBuffSize);
            if (read <= 0) {
                throw std::runtime_error("TiffTools: Error by reading of tif strip");
            }
        }
    }
    if (dir.channels == 1) {
        channelRasters[0].copyTo(output);
    }
    else {
        cv::merge(channelRasters, output);
    }
    return;
}

void TiffTools::readDirRaster(const std::string& filePath, int dir, cv::OutputArray output) {
    TIFFKeeper tiff(filePath);
    std::vector<TiffDirectory> dirs;
    scanFile(tiff.getHandle(), dirs);
    if (dir >= dirs.size()) {
        RAISE_RUNTIME_ERROR << "TiffTools::readDirRaster: Invalid directory index " << dir
            << ", file contains only " << dirs.size() << " directories.";
	}
    readDirRaster(tiff.getHandle(), dirs[dir], output);
}

void TiffTools::readDirRaster(libtiff::TIFF* tiff, const TiffDirectory& dir, cv::OutputArray output) {
    if (dir.tiled) {
        readTiledDir(tiff, dir, output);
    }
    else {
        readStripedDir(tiff, dir, output);
	}
}


void TiffTools::readJ2KStripedDir(libtiff::TIFF* file, const TiffDirectory& dir, cv::OutputArray output) {
    if (!dir.interleaved && dir.channels != 1) {
        RAISE_RUNTIME_ERROR << "TiffTools: planar JPEG 2000 strips are not supported. Directory " << dir.dirIndex;
    }
    setCurrentDirectory(file, dir);
    output.create(cv::Size(dir.width, dir.height), CV_MAKETYPE(CVTools::toOpencvType(dir.dataType), dir.channels));
    cv::Mat imageRaster = output.getMat();
    const bool yuv = dir.channels == 3 && dir.compression == 33003;
    const int rowsPerStrip = dir.rowsPerStrip > 0 ? dir.rowsPerStrip : dir.height;
    std::vector<uint8_t> rawStrip;
    for (int strip = 0, row = 0; row < dir.height; strip++, row += rowsPerStrip) {
        const auto rawSize = libtiff::TIFFRawStripSize(file, strip);
        if (rawSize <= 0) {
            RAISE_RUNTIME_ERROR << "TiffTools: cannot get the size of strip " << strip << " of directory " << dir.dirIndex;
        }
        rawStrip.resize(rawSize);
        const auto readBytes = libtiff::TIFFReadRawStrip(file, strip, rawStrip.data(), rawSize);
        if (readBytes <= 0) {
            RAISE_RUNTIME_ERROR << "TiffTools: error reading raw strip " << strip << " of directory " << dir.dirIndex;
        }
        rawStrip.resize(readBytes);
        cv::Mat stripRaster;
        ImageTools::decodeJp2KStream(rawStrip, stripRaster, {}, yuv);
        const cv::Rect stripRect(0, row, dir.width, std::min(rowsPerStrip, dir.height - row));
        // A strip may decode larger than the rows it carries -- an encoder can pad the last
        // one to the full rows-per-strip, as edge tiles are padded -- so the excess is
        // cropped. Smaller, or of another type, is a strip that does not fit the directory.
        if (stripRaster.cols < stripRect.width || stripRaster.rows < stripRect.height
            || stripRaster.type() != imageRaster.type()) {
            RAISE_RUNTIME_ERROR << "TiffTools: strip " << strip << " of directory " << dir.dirIndex
                << " decodes to " << stripRaster.cols << "x" << stripRaster.rows << " type " << stripRaster.type()
                << " instead of at least " << stripRect.width << "x" << stripRect.height
                << " type " << imageRaster.type();
        }
        stripRaster(cv::Rect(0, 0, stripRect.width, stripRect.height)).copyTo(imageRaster(stripRect));
    }
}

void TiffTools::readStripedDir(libtiff::TIFF* file, const TiffDirectory& dir, cv::OutputArray output) {
    // libtiff has no codec for JPEG 2000, so its strips are decoded here, as tiles are.
    if (dir.compression == 34712 || dir.compression == 33003 || dir.compression == 33005) {
        readJ2KStripedDir(file, dir, output);
    }
    else if (!dir.interleaved) {
        readPlanarStripedDir(file, dir, output);
    }
    else {
        std::vector<uint8_t> rgbaRaster;
        bool notRGB = dir.photometric == 6 || dir.photometric == 8 || dir.photometric == 9 || dir.photometric == 10;
        if (notRGB) {
            readNotRGBStripedDir(file, dir, output);
        }
        else {
            readRegularStripedDir(file, dir, output);
        }
    }
    return;
}


void TiffTools::readTile(libtiff::TIFF* hFile, const TiffDirectory& dir, int tile,
                         const std::vector<int>& channelIndices, cv::OutputArray output) {
    if (!dir.tiled) {
        throw std::runtime_error("TiffTools: Expected tiled configuration, received striped");
    }
    setCurrentDirectory(hFile, dir);

    if (dir.compression == 34712 || dir.compression == 33003 || dir.compression == 33005) {
        readJ2KTile(hFile, dir, tile, channelIndices, output);
    }
    else if (dir.photometric == 6 || dir.photometric == 8 || dir.photometric == 9 || dir.photometric == 10) {
        readNotRGBTile(hFile, dir, tile, channelIndices, output);
    }
    else {
        readRegularTile(hFile, dir, tile, channelIndices, output);
    }
}

void TiffTools::readRegularTile(libtiff::TIFF* hFile, const TiffDirectory& dir, int tile,
                                const std::vector<int>& channelIndices, cv::OutputArray output) {
    cv::Size tileSize = {dir.tileWidth, dir.tileHeight};
    DataType dt = dir.dataType;
    setCurrentDirectory(hFile, dir);
    if (dir.interleaved) {
        cv::Mat tileRaster;
        tileRaster.create(tileSize, CV_MAKETYPE(CVTools::toOpencvType(dt), dir.channels));
        uint8_t* buffBegin = tileRaster.data;
        auto buffSize = tileRaster.total() * tileRaster.elemSize();
        auto readBytes = libtiff::TIFFReadEncodedTile(hFile, tile, buffBegin, buffSize);
        if (readBytes <= 0) {
            RAISE_RUNTIME_ERROR << "TiffTools: Error reading encoded tiff tile "
                << tile << " of directory " << dir.dirIndex << ". Compression: " << dir.compression;
        }
        if (channelIndices.empty() || (channelIndices.size() == 1 && dir.channels == 1)) {
            tileRaster.copyTo(output);
        }
        else if (channelIndices.size() == 1) {
            cv::extractChannel(tileRaster, output, channelIndices[0]);
        }
        else {
            std::vector<cv::Mat> channelRasters;
            channelRasters.resize(channelIndices.size());
            for (int i = 0; i < static_cast<int>(channelIndices.size()); ++i) {
                cv::extractChannel(tileRaster, channelRasters[i], channelIndices[i]);
            }
            cv::merge(channelRasters, output);
        }
    }
    else {
        std::vector<cv::Mat> channelRasters(channelIndices.size());
        int channelSize = tileSize.area() * Tools::dataTypeSize(dt);
        int tilesAlongX = (dir.width - 1) / dir.tileWidth + 1;
        int row = tile / tilesAlongX;
        int col = tile - row * tilesAlongX;
        int tileX = col * dir.tileWidth;
        int tileY = row * dir.tileHeight;
        for (int channelIndex = 0; channelIndex < channelIndices.size(); ++channelIndex) {
            int channel = channelIndices[channelIndex];
            channelRasters[channelIndex].create(tileSize, CV_MAKETYPE(CVTools::toOpencvType(dt), 1));
            uint8_t* channelBegin = channelRasters[channelIndex].data;
            int tileRawNo = TIFFComputeTile(hFile, tileX, tileY, 0, channel);
            auto readBytes = TIFFReadEncodedTile(hFile, tileRawNo, channelBegin, channelSize);
            if (readBytes != channelSize) {
                RAISE_RUNTIME_ERROR << "TiffTools: Error reading encoded tiff tile "
                    << tile << " of directory " << dir.dirIndex << ". Compression: " << dir.compression;
            }
        }
        cv::merge(channelRasters, output);
    }
}


void TiffTools::readJ2KTile(libtiff::TIFF* hFile, const TiffDirectory& dir, int tile,
                            const std::vector<int>& channelIndices, cv::OutputArray output) {
    const auto tileSize = libtiff::TIFFTileSize(hFile);
    std::vector<uint8_t> rawTile(tileSize);
    if (dir.interleaved || dir.channels == 1) {
        // process interleaved channels
        libtiff::tmsize_t readBytes = libtiff::TIFFReadRawTile(hFile, tile, rawTile.data(), (int)rawTile.size());
        if (readBytes <= 0) {
            throw std::runtime_error("TiffTools: Error reading raw tile");
        }
        bool yuv = dir.channels == 3 && dir.compression == 33003;
        rawTile.resize(readBytes);
        ImageTools::decodeJp2KStream(rawTile, output, channelIndices, yuv);
    }
    else {
        throw std::runtime_error("Not implemented");
    }
}

void TiffTools::readNotRGBTile(libtiff::TIFF* hFile, const TiffDirectory& dir, int tile,
                               const std::vector<int>& channelIndices, cv::OutputArray output) {
    cv::Size tileSize = {dir.tileWidth, dir.tileHeight};
    DataType dt = dir.dataType;
    cv::Mat tileRaster;
    tileRaster.create(tileSize, CV_MAKETYPE(CVTools::toOpencvType(dt), 4));
    setCurrentDirectory(hFile, dir);
    uint32_t* buffBegin = reinterpret_cast<uint32_t*>(tileRaster.data);

    int cols = (dir.width - 1) / dir.tileWidth + 1;
    int rows = (dir.height - 1) / dir.tileHeight + 1;
    int row = tile / cols;
    int col = tile - row * cols;
    int tileX = col * dir.tileWidth;
    int tileY = row * dir.tileHeight;
    SLIDEIO_LOG(INFO) << "TiffTools::readNotRGBTile: Reading tile " << tile
        << " from directory:" << dir.dirIndex << " at position " << tileX << "," << tileY;
    auto readBytes = libtiff::TIFFReadRGBATile(hFile, tileX, tileY, buffBegin);
    if (readBytes <= 0) {
        RAISE_RUNTIME_ERROR << "TiffTools: Error reading encoded tiff tile "
            << tile << " of directory " << dir.dirIndex << ". Compression: " << dir.compression;
    }

    std::vector<int> channelMapping = {0, 1, 2, 3};
    if (!Endian::isLittleEndian()) {
        std::reverse(channelMapping.begin(), channelMapping.end());
    }
    cv::Mat flipped;

    if (channelIndices.empty()) {
        std::vector<cv::Mat> channelRasters;
        channelRasters.resize(3);
        for (int channelIndex = 0; channelIndex < 3; ++channelIndex) {
            const int correctedIndex = channelMapping[channelIndex]; // correct the channel index for big endian
            cv::extractChannel(tileRaster, channelRasters[channelIndex], correctedIndex);
        }
        cv::merge(channelRasters, flipped);
    }
    else if (channelIndices.size() == 1) {
        if(channelIndices[0] < 0 || channelIndices[0] >= static_cast<int>(channelMapping.size())) {
            RAISE_RUNTIME_ERROR << "TiffTools::readNotRGBTile: channel index out of range: "
                << channelIndices[0] << ". Valid range is [0, " << channelMapping.size() - 1 << "]";
        }
        const int correctedIndex = channelMapping[channelIndices[0]]; // correct the channel index for big endian
        cv::extractChannel(tileRaster, flipped, correctedIndex);
    }
    else {
        std::vector<cv::Mat> channelRasters;
        channelRasters.resize(channelIndices.size());
        for (int i = 0; i < static_cast<int>(channelIndices.size()); ++i) {
            if(channelIndices[i] < 0 || channelIndices[i] >= static_cast<int>(channelMapping.size())) {
                RAISE_RUNTIME_ERROR << "TiffTools::readNotRGBTile: channel index out of range: "
                    << channelIndices[i] << ". Valid range is [0, " << channelMapping.size() - 1 << "]";
            }
            const int correctedIndex = channelMapping[channelIndices[i]];
            // correct the channel index for big endian
            cv::extractChannel(tileRaster, channelRasters[i], correctedIndex);
        }
        cv::merge(channelRasters, flipped);
    }
    cv::flip(flipped, output, 0);
}

void TiffTools::writeDirectory(libtiff::TIFF* tiff) {
    libtiff::TIFFWriteDirectory(tiff);
}

inline uint16_t bitsPerSampleDataType(DataType dt) {
    int ds = Tools::dataTypeSize(dt);
    return (uint16_t)(ds * 8);
}

uint16_t computeDirectoryPhotometric(TiffDirectory dir) {
    const DataType dt = dir.dataType;
    const int numChannels = dir.channels;
    uint16_t photometric = PHOTOMETRIC_MINISBLACK;
    if (dt == DataType::DT_Byte && numChannels == 3) {
        photometric = PHOTOMETRIC_RGB;
    }
    return photometric;
}


void TiffTools::setTags(libtiff::TIFF* tiff, const TiffDirectory& dir) {
    const uint16_t numChannels = (uint16_t)dir.channels;
    libtiff::TIFFSetField(tiff, TIFFTAG_SAMPLESPERPIXEL, numChannels);
    const uint16_t bitsPerSample = bitsPerSampleDataType(dir.dataType);
    libtiff::TIFFSetField(tiff, TIFFTAG_BITSPERSAMPLE, bitsPerSample);
    const uint16_t compression = compressSlideioToTiff(dir.slideioCompression);
    libtiff::TIFFSetField(tiff, TIFFTAG_COMPRESSION, compression);
    libtiff::TIFFSetField(tiff, TIFFTAG_IMAGEWIDTH, dir.width);
    libtiff::TIFFSetField(tiff, TIFFTAG_IMAGELENGTH, dir.height);
    libtiff::TIFFSetField(tiff, TIFFTAG_TILEWIDTH, dir.tileWidth);
    libtiff::TIFFSetField(tiff, TIFFTAG_TILELENGTH, dir.tileHeight);;
    libtiff::TIFFSetField(tiff, TIFFTAG_IMAGEDESCRIPTION, dir.description.c_str());
    libtiff::TIFFSetField(tiff, TIFFTAG_PLANARCONFIG, 1);
    Resolution res = dir.res;
    double rx = (res.x > 0) ? 0.01 / res.x : 0.;
    double ry = (res.y > 0.) ? 0.01 / res.y : 0.;
    libtiff::TIFFSetField(tiff, TIFFTAG_XRESOLUTION, (float)(rx));
    libtiff::TIFFSetField(tiff, TIFFTAG_YRESOLUTION, (float)(ry));
    libtiff::TIFFSetField(tiff, TIFFTAG_RESOLUTIONUNIT, RESUNIT_CENTIMETER);
    libtiff::TIFFSetField(tiff, TIFFTAG_XPOSITION, 0);
    libtiff::TIFFSetField(tiff, TIFFTAG_YPOSITION, 0);
    setTiffDataType(tiff, dir.dataType);
    uint16_t phm = computeDirectoryPhotometric(dir);
    libtiff::TIFFSetField(tiff, TIFFTAG_PHOTOMETRIC, phm);
    libtiff::TIFFSetField(tiff, TIFFTAG_JPEGQUALITY, dir.compressionQuality);
    if (dir.slideioCompression == Compression::Jpeg) {
        // Tiles are written via TIFFWriteRawTile with abbreviated JPEG streams
        // (no DQT/DHT). Provide the shared quantization/Huffman tables once
        // here so libtiff emits them into TIFFTAG_JPEGTABLES on directory
        // finalize. Tables must match what jpeglibEncodeAbbreviated produces
        // for (channels, quality).
        std::vector<uint8_t> jpegTables;
        ImageTools::computeJpegTables(numChannels, dir.compressionQuality, jpegTables);
        libtiff::TIFFSetField(tiff, TIFFTAG_JPEGTABLES,
            static_cast<uint32_t>(jpegTables.size()), jpegTables.data());
    }
    libtiff::TIFFSetField(tiff, TIFFTAG_SOFTWARE, dir.software.c_str());
    libtiff::TIFFSetField(tiff, TIFFTAG_SUBFILETYPE, dir.subFileType);
	uint16_t sampleFormat = 0;
    switch (dir.dataType) {
    case DataType::DT_Byte:
    case DataType::DT_UInt16:
    case DataType::DT_UInt32:
    case DataType::DT_UInt64:
        sampleFormat = SAMPLEFORMAT_UINT;
        break;
    case DataType::DT_Int8:
    case DataType::DT_Int16:
    case DataType::DT_Int32:
    case DataType::DT_Int64:
        sampleFormat = SAMPLEFORMAT_INT;
        break;
    case DataType::DT_Float16:
    case DataType::DT_Float32:
    case DataType::DT_Float64:
        sampleFormat = SAMPLEFORMAT_IEEEFP;
        break;
    default:
        break;
    }

    if (sampleFormat !=0 ) {
        libtiff::TIFFSetField(tiff, TIFFTAG_SAMPLEFORMAT, sampleFormat);
	}
}

void TiffTools::initSubDirs(libtiff::TIFF* tiff, int numDirs) {
    std::vector<uint64> subIFDOffsets(numDirs, 0);
    libtiff::TIFFSetField(tiff, TIFFTAG_SUBIFD, numDirs, subIFDOffsets.data());
}

void TiffTools::writeTile(libtiff::TIFF* tiff, int x, int y, Compression compression,
                          const cv::Mat& tileRaster, const EncodeParameters& parameters,
                          uint8_t* buffer, int bufferSize) {
    if (compression == Compression::Jpeg) {
        const uint32_t tile = libtiff::TIFFComputeTile(tiff, x, y, 0, 0);
        const size_t dataSize = tileRaster.total() * tileRaster.elemSize();
        const int64_t written = libtiff::TIFFWriteEncodedTile(tiff, tile, tileRaster.data, dataSize);
        if ((int64_t)dataSize != written) {
            RAISE_RUNTIME_ERROR << "Error by writing tiff tile";
        }
    }
    else if (compression == Compression::Jpeg2000) {
        const uint32_t tile = libtiff::TIFFComputeTile(tiff, x, y, 0, 0);
        std::vector<uint8_t> buff;
        if (buffer == nullptr || bufferSize <= 0) {
            const size_t dataSize = tileRaster.total() * tileRaster.elemSize();
            buff.resize(dataSize);
            buffer = buff.data();
            bufferSize = (int)dataSize;
        }
        const JP2KEncodeParameters& jp2param =
            static_cast<const JP2KEncodeParameters&>(parameters);
        int dataSize = ImageTools::encodeJp2KStream(tileRaster, buffer, bufferSize, jp2param);
        if (dataSize <= 0) {
            RAISE_RUNTIME_ERROR << "JPEG 2000 Encoding failed";
        }
        auto written = libtiff::TIFFWriteRawTile(tiff, tile, buffer, dataSize);
    }
    else {
        RAISE_RUNTIME_ERROR << "Unsupported compression: " << compression;
    }
    // uint32_t tile = libtiff::TIFFComputeTile(tiff, x, y, 0, 0);
    // int64_t written = libtiff::TIFFWriteRawTile(tiff, tile, encodedStream.data(), encodedStream.size());
    // if((int64_t)encodedStream.size() != written) {
    //      RAISE_RUNTIME_ERROR << "Error by writing tiff tile";
    //}
}

std::string TiffTools::readStringTag(libtiff::TIFF* tiff, uint16_t tag) {
    std::string result;
    char* value = nullptr;
    if (libtiff::TIFFGetField(tiff, tag, &value)) {
        result = value;
    }
    return result;
}

std::string TiffTools::readXmlPacket(libtiff::TIFF* tiff, const TiffDirectory& dir) {
    setCurrentDirectory(tiff, dir);
    uint32_t count = 0;
    void* data = nullptr;
    if (!libtiff::TIFFGetField(tiff, TIFFTAG_XMLPACKET, &count, &data) || !data || count == 0) {
        return std::string();
    }
    const char* bytes = static_cast<const char*>(data);
    return std::string(bytes, strnlen(bytes, count));
}

bool TiffTools::hasXmlPacket(libtiff::TIFF* tiff, const TiffDirectory& dir) {
    setCurrentDirectory(tiff, dir);
    uint32_t count = 0;
    void* data = nullptr;
    return libtiff::TIFFGetField(tiff, TIFFTAG_XMLPACKET, &count, &data) != 0;
}

void TiffTools::setXmlPacket(libtiff::TIFF* tiff, const std::string& bytes) {
    libtiff::TIFFSetField(tiff, TIFFTAG_XMLPACKET, static_cast<uint32_t>(bytes.size()), bytes.data());
}

void TiffTools::setImageDepth(libtiff::TIFF* tiff, uint32_t depth) {
    libtiff::TIFFSetField(tiff, TIFFTAG_IMAGEDEPTH, depth);
}

uint32_t TiffTools::readImageDepth(libtiff::TIFF* tiff, const TiffDirectory& dir) {
    setCurrentDirectory(tiff, dir);
    uint32_t depth = 1;
    if (!libtiff::TIFFGetField(tiff, TIFFTAG_IMAGEDEPTH, &depth)) {
        depth = 1;
    }
    return depth;
}

int TiffTools::getNumberOfDirectories(libtiff::TIFF* tiff) {
    return libtiff::TIFFNumberOfDirectories(tiff);
}

void TiffTools::writeRawTile(libtiff::TIFF* tiff, int x, int y, const uint8_t* data, int size) {
    const uint32_t tile = libtiff::TIFFComputeTile(tiff, x, y, 0, 0);
    auto written = libtiff::TIFFWriteRawTile(tiff, tile, (void*)data, size);
    if (written <= 0) {
        RAISE_RUNTIME_ERROR << "Error by writing tiff tile";
	}
}

void TiffTools::setCurrentDirectory(libtiff::TIFF* hFile, const TiffDirectory& dir) {
    uint64_t offset = libtiff::TIFFCurrentDirOffset(hFile);
    if (offset != dir.byteOffset) {
        if (!libtiff::TIFFSetSubDirectory(hFile, dir.byteOffset)) {
            RAISE_RUNTIME_ERROR << "TiffTools: error by setting current sub-directory to offset: " << dir.byteOffset;
        }
    }
    offset = libtiff::TIFFCurrentDirOffset(hFile);
    if (offset) {
        if (offset != dir.byteOffset) {
            RAISE_RUNTIME_ERROR << "TiffTools: error by setting current directory. Expected: ("
                << dir.offset << "). Received: ("
                << offset << ")";
        }
    }
}

void TiffTools::scaleBlockToDirectory(const TiffDirectory& basisDir, const TiffDirectory& dir,
                                      const cv::Rect& basisDirRect, cv::Rect& dirBlockRect) {
    RAISE_RUNTIME_ERROR << "Not tested";
    // scale coefficients to scale original image to the directory image
    const double zoomImageToDirX = static_cast<double>(dir.width) / static_cast<double>(dir.width);
    const double zoomImageToDirY = static_cast<double>(dir.height) / static_cast<double>(dir.height);

    // rectangle on the directory zoom level
    dirBlockRect.x = static_cast<int>(std::floor(static_cast<double>(basisDirRect.x) * zoomImageToDirX));
    dirBlockRect.y = static_cast<int>(std::floor(static_cast<double>(basisDirRect.y) * zoomImageToDirY));
    int xn = basisDirRect.x + basisDirRect.width;
    int yn = basisDirRect.y + basisDirRect.height;
    int dxn = static_cast<int>(std::ceil(static_cast<double>(xn) * zoomImageToDirX));
    int dyn = static_cast<int>(std::ceil(static_cast<double>(yn) * zoomImageToDirY));
    dirBlockRect.width = dxn - dirBlockRect.x;
    dirBlockRect.height = dyn - dirBlockRect.y;
}

void TiffTools::readTiledDir(libtiff::TIFF* tiff, const TiffDirectory& dir, cv::OutputArray output) {
    if (!dir.tiled) {
        RAISE_RUNTIME_ERROR << "TiffTools::readTiledDir: Expected tiled configuration, received striped";
    }

    // Set the current directory
    setCurrentDirectory(tiff, dir);

    // Calculate the number of tiles
    const int tilesAcross = (dir.width + dir.tileWidth - 1) / dir.tileWidth;
    const int tilesDown = (dir.height + dir.tileHeight - 1) / dir.tileHeight;
    const int totalTiles = tilesAcross * tilesDown;

    // Create output image
    const cv::Size imageSize(dir.width, dir.height);
    const DataType dt = dir.dataType;
    const int cvType = CVTools::toOpencvType(dt);
    output.create(imageSize, CV_MAKETYPE(cvType, dir.channels));
    cv::Mat imageMat = output.getMat();

    // Read tiles and assemble the image
    for (int tileIndex = 0; tileIndex < totalTiles; ++tileIndex) {
        // Calculate tile position
        const int tileRow = tileIndex / tilesAcross;
        const int tileCol = tileIndex % tilesAcross;
        const int tileX = tileCol * dir.tileWidth;
        const int tileY = tileRow * dir.tileHeight;

        // Calculate actual tile size (may be smaller at edges)
        const int actualTileWidth = std::min(dir.tileWidth, dir.width - tileX);
        const int actualTileHeight = std::min(dir.tileHeight, dir.height - tileY);

        // Read the tile
        cv::Mat tileMat;
        std::vector<int> channelIndices; // Empty means all channels

        try {
            readTile(tiff, dir, tileIndex, channelIndices, tileMat);
        }
        catch (const std::exception& ex) {
            RAISE_RUNTIME_ERROR << "TiffTools::readTiledDir: Failed to read tile "
                << tileIndex << " at position (" << tileX << "," << tileY << "): " << ex.what();
        }

        // Validate tile dimensions
        if (tileMat.empty()) {
            RAISE_RUNTIME_ERROR << "TiffTools::readTiledDir: Empty tile read at index " << tileIndex;
        }

        // Extract the valid portion of the tile (may be smaller at edges)
        cv::Rect tileValidRect(0, 0, actualTileWidth, actualTileHeight);
        cv::Mat validTileMat = tileMat(tileValidRect);

        // Define the region in the output image
        cv::Rect imageRect(tileX, tileY, actualTileWidth, actualTileHeight);

        // Validate the destination rectangle
        if (imageRect.x + imageRect.width > imageMat.cols ||
            imageRect.y + imageRect.height > imageMat.rows) {
            RAISE_RUNTIME_ERROR << "TiffTools::readTiledDir: Tile " << tileIndex
                << " extends beyond image boundaries";
        }

        // Copy tile data to the output image
        cv::Mat imageRoi = imageMat(imageRect);
        validTileMat.copyTo(imageRoi);
    }

    SLIDEIO_LOG(INFO) << "TiffTools::readTiledDir: Successfully read tiled directory "
        << dir.dirIndex << " (" << tilesAcross << "x" << tilesDown << " tiles)";
}
