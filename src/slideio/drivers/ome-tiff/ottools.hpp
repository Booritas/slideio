// This file is part of slideio project.
// It is subject to the license terms in the LICENSE file found in the top-level directory
// of this distribution and at http://slideio.com/license.html.
#pragma once

#include "slideio/drivers/ome-tiff/ot_api_def.hpp"
#include <opencv2/core.hpp>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace tinyxml2 { class XMLElement; }

#include "otscene.hpp"
#include "slideio/core/slideio_enums.hpp"

namespace slideio
{
    namespace ometiff
    {
        class SLIDEIO_OMETIFF_EXPORTS OTTools
        {
        public:
			static DataType stringToDataType(const std::string& type);
            /**@brief Metres per one of the named OME UnitsLength, or nullopt if it is
             * not a length we can read. "pixel" and "reference frame" are legal values
             * of the enumeration but not lengths, so they are nullopt too. The
             * micrometre is accepted spelt with the micro sign (U+00B5), the Greek
             * small letter mu (U+03BC) or as plain "um". */
            static std::optional<double> lengthUnitToMeters(const std::string& units);
            /**@brief value in the named unit as metres, or 0 (unknown) if the unit
             * cannot be read. Callers that have a better source for the length,
             * such as the TIFF directory resolution, should ask lengthUnitToMeters
             * and fall back to it rather than take the 0. */
            static double convertToMeters(double value, const std::string& units);
            static double convertToSeconds(double tResolution, const std::string& units);
            /**@brief Seconds per one of the named OME time unit, or nullopt if it is
             * not one we know. Callers converting a recorded time must refuse an
             * unreadable unit rather than assume seconds: reporting a millisecond as
             * a second is worse than reporting no time at all. */
            static std::optional<double> timeUnitToSeconds(const std::string& units);
            /**@brief PhysicalSizeZ of a Pixels element in metres, 0 if unstated.
             * An absent PhysicalSizeZUnit means micrometres, which is the schema
             * default, not metres. */
            static double readZSliceResolution(const tinyxml2::XMLElement* pixels);
            /**@brief The interval between time points, in seconds, 0 if unstated or if
             * its unit cannot be read.
             *
             * Reads TimeIncrement, falling back to the non-standard PhysicalSizeT
             * that slideio own converter writes. */
            static double readTFrameResolution(const tinyxml2::XMLElement* pixels);
            /**@brief OME AcquisitionDate (an xsd:dateTime) as seconds since
             * 1970-01-01T00:00:00Z, or nullopt if it cannot be read.
             *
             * Read as UTC when the text carries no offset, so one file yields one
             * epoch whatever the timezone of the machine reading it. */
            static std::optional<int64_t> parseAcquisitionDate(const std::string& text);
            /**@brief Per-plane DeltaT values of a Pixels element, in seconds, indexed
             * (t * numZSlices + z) * numChannels + c, exactly as the file states them.
             *
             * nullopt unless every plane of the scene states a readable DeltaT: the
             * result is addressed by plane, so a gap would leave one plane reporting
             * a time that belongs to no plane at all. Applying the origin rule of
             * CVScene::getPlaneTimestamp() is the caller's job. */
            static std::optional<std::vector<double>> collectPlaneTimestamps(
                const tinyxml2::XMLElement* pixels, int numTFrames, int numChannels,
                int numZSlices);
        };
    }
}
