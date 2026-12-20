// This file is part of slideio project.
// It is subject to the license terms in the LICENSE file found in the top-level directory
// of this distribution and at http://slideio.com/license.html.
#include "slideio/drivers/ome-tiff/ottools.hpp"
#include <unordered_map>
#include <cmath>
#include <map>
#include <tinyxml2.h>

#include "slideio/core/log.hpp"
#include "slideio/core/tools/tools.hpp"

using namespace slideio;
using namespace slideio::ometiff;

DataType OTTools::stringToDataType(const std::string& type) {
    // normalize input to lowercase for case-insensitive comparison
    std::string caseInsensitiveType = type;
    std::transform(caseInsensitiveType.begin(), caseInsensitiveType.end(), caseInsensitiveType.begin(), [](unsigned char c){ return std::tolower(c); });
	if (caseInsensitiveType == "int8") {
		return DataType::DT_Int8;
	}
	if (caseInsensitiveType == "uint8") {
		return DataType::DT_Byte;
	}
	if (caseInsensitiveType == "uint16") {
		return DataType::DT_UInt16;
	}
	if (caseInsensitiveType == "uint32") {
		return DataType::DT_UInt32;
	}
	if (caseInsensitiveType == "uint64") {
		return DataType::DT_UInt64;
	}
	if (caseInsensitiveType == "int8") {
		return DataType::DT_Int8;
	}
	if (caseInsensitiveType == "int16") {
		return DataType::DT_Int16;
	}
	if (caseInsensitiveType == "int32") {
		return DataType::DT_Int32;
	}
	if (caseInsensitiveType == "int64") {
		return DataType::DT_Int64;
	}
	if (caseInsensitiveType == "float") {
		return DataType::DT_Float32;
	}
	if (caseInsensitiveType == "double") {
		return DataType::DT_Float64;
	}
	return DataType::DT_Unknown;
}

std::optional<double> OTTools::lengthUnitToMeters(const std::string& unit) {
	// The OME UnitsLength enumeration, metres per unit. Prefixes are case
	// sensitive: Ym is the yottametre and ym the yoctometre.
	static const std::unordered_map<std::string, double> factors = {
		{"Ym", 1e24}, {"Zm", 1e21}, {"Em", 1e18}, {"Pm", 1e15}, {"Tm", 1e12},
		{"Gm", 1e9}, {"Mm", 1e6}, {"km", 1e3}, {"hm", 1e2}, {"dam", 1e1},
		{"m", 1.0},
		{"dm", 1e-1}, {"cm", 1e-2}, {"mm", 1e-3},
		{"\xC2\xB5m", 1e-6},  // U+00B5 MICRO SIGN, the schema's spelling
		{"\xCE\xBCm", 1e-6},  // U+03BC GREEK SMALL LETTER MU, which some writers emit
		{"um", 1e-6},
		{"nm", 1e-9}, {"pm", 1e-12}, {"fm", 1e-15}, {"am", 1e-18}, {"zm", 1e-21}, {"ym", 1e-24},
		{"\xC3\x85", 1e-10},  // U+00C5 Angstrom
		{"thou", 0.0000254}, {"mil", 0.0000254},
		{"li", 0.0254 / 12.0},  // line, a twelfth of an inch
		{"in", 0.0254}, {"ft", 0.3048}, {"yd", 0.9144}, {"mi", 1609.344},
		{"ua", 149597870700.0}, {"ly", 9.4607e15}, {"pc", 3.0857e16},
		{"pt", 0.0254 / 72.0},  // point, a seventy-second of an inch
		// "pixel" and "reference frame" are in the enumeration but are not lengths.
	};
	const auto it = factors.find(unit);
	if (it == factors.end()) {
		return std::nullopt;
	}
	return it->second;
}

double OTTools::convertToMeters(double value, const std::string& unit) {
	const auto factor = lengthUnitToMeters(unit);
	if (!factor) {
		SLIDEIO_LOG(WARNING) << "OTTools::convertToMeters: unsupported unit: '" << unit << "'";
		return 0.;
	}
	return value * *factor;
}

double OTTools::convertToSeconds(double tResolution, const std::string& units) {
	if (units == "s") {
		return tResolution;
	}
	else if (units == "ms") {
		return tResolution * 0.001;
	}
	else if (units == "us") {
		return tResolution * 0.000001;
	}
	else if (units == "ns") {
		return tResolution * 0.000000001;
	}
	else if (units == "ps") {
		return tResolution * 0.000000000001;
	}
	else if (units == "fs") {
		return tResolution * 0.000000000000001;
	}
	else if (units == "as") {
		return tResolution * 0.000000000000000001; // Attosecond
	}
	else if (units == "zs") {
		return tResolution * 0.000000000000000000001; // Zeptosecond
	}
	else if (units == "ys") {
		return tResolution * 0.000000000000000000000001; // Yoctosecond
	}
	else if (units == "min") {
		return tResolution * 60.0; // Minute
	}
	else if (units == "h") {
		return tResolution * 3600.0; // Hour
	}
	else if (units == "d") {
		return tResolution * 86400.0; // Day
	}
	SLIDEIO_LOG(WARNING) << "OTTools::convertToSeconds: unsupported unit: " << units;
    return tResolution;
}

std::optional<double> OTTools::timeUnitToSeconds(const std::string& units) {
    static const std::map<std::string, double> scales = {
        {"s", 1.0},
        {"ms", 1e-3},
        {"us", 1e-6},
        {"\xc2\xb5s", 1e-6},   // UTF-8 micro sign, which is what OME writes
        {"ns", 1e-9},
        {"ps", 1e-12},
        {"fs", 1e-15},
        {"as", 1e-18},
        {"zs", 1e-21},
        {"ys", 1e-24},
        {"min", 60.0},
        {"h", 3600.0},
        {"d", 86400.0},
    };
    const auto it = scales.find(units);
    if (it == scales.end()) {
        return std::nullopt;
    }
    return it->second;
}

std::optional<int64_t> OTTools::parseAcquisitionDate(const std::string& text) {
    // xsd:dateTime, which is the same grammar CZI states its sub-block times in,
    // so the civil-date arithmetic lives in core rather than twice here. Whole
    // seconds: the getter reports an epoch second and the fraction is dropped.
    // Not quite exactly -- parseIso8601 returns a double, whose ULP in this era
    // is around 2.4e-7, so a fraction of seven or more nines has already landed
    // on the next second by the time floor sees it.
    const auto epoch = Tools::parseIso8601(text);
    if (!epoch) {
        SLIDEIO_LOG(WARNING) << "OTTools: unreadable AcquisitionDate '" << text << "'";
        return std::nullopt;
    }
    return static_cast<int64_t>(std::floor(*epoch));
}

std::optional<std::vector<double>> OTTools::collectPlaneTimestamps(
    const tinyxml2::XMLElement* pixels, int numTFrames, int numChannels, int numZSlices) {
    if (pixels == nullptr || numTFrames <= 0 || numChannels <= 0 || numZSlices <= 0) {
        return std::nullopt;
    }
    // Checked before anything is sized from the metadata. Most files state no
    // Plane element at all, and the sizes are attributes a corrupt file is free
    // to inflate: allocating first would turn that into a bad_alloc escaping
    // openFile rather than the driver's usual metadata error.
    if (pixels->FirstChildElement("Plane") == nullptr) {
        return std::nullopt;
    }
    const size_t planeCount =
        static_cast<size_t>(numTFrames) * numChannels * numZSlices;
    std::vector<double> timestamps(planeCount, 0.);
    std::vector<bool> stated(planeCount, false);
    size_t statedCount = 0;

    for (const tinyxml2::XMLElement* plane = pixels->FirstChildElement("Plane");
         plane != nullptr;
         plane = plane->NextSiblingElement("Plane")) {
        double delta = 0.;
        if (plane->QueryDoubleAttribute("DeltaT", &delta) != tinyxml2::XML_SUCCESS) {
            // A plane that states no time. The series cannot be completed.
            return std::nullopt;
        }
        // DeltaTUnit defaults to seconds when the file does not state one.
        const char* unit = plane->Attribute("DeltaTUnit");
        double scale = 1.;
        if (unit != nullptr) {
            const auto known = timeUnitToSeconds(unit);
            if (!known) {
                SLIDEIO_LOG(WARNING) << "OTTools: unreadable DeltaTUnit '" << unit
                    << "'; discarding the plane timestamps";
                return std::nullopt;
            }
            scale = *known;
        }
        const int t = plane->IntAttribute("TheT", 0);
        const int c = plane->IntAttribute("TheC", 0);
        const int z = plane->IntAttribute("TheZ", 0);
        if (t < 0 || t >= numTFrames || c < 0 || c >= numChannels
            || z < 0 || z >= numZSlices) {
            SLIDEIO_LOG(WARNING) << "OTTools: plane (" << t << "," << c << "," << z
                << ") lies outside the scene; discarding the plane timestamps";
            return std::nullopt;
        }
        const size_t index =
            (static_cast<size_t>(t) * numZSlices + z) * numChannels + c;
        if (stated[index]) {
            // The same plane twice. Which DeltaT is the plane's own time is not
            // ours to guess, and letting the later one win would decide it
            // silently.
            SLIDEIO_LOG(WARNING) << "OTTools: plane (" << t << "," << c << "," << z
                << ") is described more than once; discarding the plane timestamps";
            return std::nullopt;
        }
        ++statedCount;
        stated[index] = true;
        timestamps[index] = delta * scale;
    }

    if (statedCount != planeCount) {
        // Either the file states no planes at all, which is normal, or it states
        // some but not all, which would leave a plane reporting a time it has not
        // got. Both mean there is no series to report.
        return std::nullopt;
    }
    return timestamps;
}

double OTTools::readZSliceResolution(const tinyxml2::XMLElement* pixels) {
    if (pixels == nullptr) {
        return 0.;
    }
    const double size = pixels->DoubleAttribute("PhysicalSizeZ", 0.0);
    const char* unit = pixels->Attribute("PhysicalSizeZUnit");
    if (unit == nullptr) {
        // The schema default for PhysicalSize*Unit is the micrometre, not the
        // metre, so an absent attribute is not a licence to return the number.
        return size * 1e-6;
    }
    return convertToMeters(size, unit);
}

double OTTools::readTFrameResolution(const tinyxml2::XMLElement* pixels) {
    if (pixels == nullptr) {
        return 0.;
    }
    // TimeIncrement is the OME-XML attribute for the interval between time
    // points. PhysicalSizeT is not in the schema at all; it is read as a
    // fallback only because slideio's own converter writes it
    // (converter/tiffconverter.cpp), so files this library produced still read
    // back. A file stating both is taken at its schema-conformant word.
    const char* unitAttribute = "TimeIncrementUnit";
    double size = pixels->DoubleAttribute("TimeIncrement", 0.0);
    if (size == 0.0 && pixels->Attribute("TimeIncrement") == nullptr) {
        size = pixels->DoubleAttribute("PhysicalSizeT", 0.0);
        unitAttribute = "PhysicalSizeTUnit";
    }
    const char* unit = pixels->Attribute(unitAttribute);
    if (unit == nullptr) {
        // The schema default for TimeIncrementUnit is the second.
        return size;
    }
    const auto scale = timeUnitToSeconds(unit);
    if (!scale) {
        SLIDEIO_LOG(WARNING) << "OTTools: unreadable " << unitAttribute << " '" << unit
            << "'; reporting no time-frame resolution";
        return 0.;
    }
    return size * (*scale);
}
