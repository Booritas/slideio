// This file is part of slideio project.
// It is subject to the license terms in the LICENSE file found in the top-level directory
// of this distribution and at http://slideio.com/license.html.
#include "slideio/transformer/stainseparation.hpp"
#include <cmath>
#include "slideio/core/slideio_enums.hpp"
#include "slideio/core/cvscene.hpp"
#include "slideio/core/exceptions.hpp"
#include "slideio/core/log.hpp"

using namespace slideio;

namespace
{
    using Vector3 = std::array<double, 3>;

    // The ImageJ Colour Deconvolution built-ins, verbatim. Authoritative as
    // written: they are what a pathologist sees in ImageJ.
    const std::vector<std::string> heNames{ "Hematoxylin", "Eosin" };
    const std::vector<Vector3> heVectors{ { 0.644211, 0.716556, 0.266844 }, { 0.092789, 0.954111, 0.283111 } };
    const std::vector<std::string> hdabNames{ "Hematoxylin", "DAB" };
    const std::vector<Vector3> hdabVectors{ { 0.650, 0.704, 0.286 }, { 0.268, 0.570, 0.776 } };
    const std::vector<std::string> hedNames{ "Hematoxylin", "Eosin", "DAB" };
    const std::vector<Vector3> hedVectors{ { 0.650, 0.704, 0.286 }, { 0.072, 0.990, 0.105 },
                                           { 0.268, 0.570, 0.776 } };
    const char* const residualName = "Residual";

    // |det(M)| below this is treated as singular. M's rows are unit length, so
    // the determinant is the volume they span and lies in [-1, 1].
    const double singularThreshold = 1e-6;

    Vector3 normalise(const Vector3& v)
    {
        const double length = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
        return { v[0] / length, v[1] / length, v[2] / length };
    }
}

StainSeparation::StainSeparation()
{
    m_type = TransformationType::StainSeparation;
}

void StainSeparation::setCustomStains(const std::vector<std::string>& names,
                                      const std::vector<std::array<double, 3>>& vectors)
{
    if (names.size() != vectors.size()) {
        RAISE_RUNTIME_ERROR << "StainSeparation: " << names.size() << " stain names for "
                            << vectors.size() << " stain vectors";
    }
    if (vectors.size() != 2 && vectors.size() != 3) {
        RAISE_RUNTIME_ERROR << "StainSeparation: a custom stain matrix needs 2 or 3 stains, received "
                            << vectors.size();
    }
    m_customNames = names;
    m_customVectors = vectors;
    m_preset = StainPreset::Custom;
}

std::vector<std::string> StainSeparation::getStainNames() const
{
    switch (m_preset) {
    case StainPreset::HE: return heNames;
    case StainPreset::HDAB: return hdabNames;
    case StainPreset::HED: return hedNames;
    case StainPreset::Custom:
    default: return m_customNames;
    }
}

std::vector<std::array<double, 3>> StainSeparation::getStainVectors() const
{
    switch (m_preset) {
    case StainPreset::HE: return heVectors;
    case StainPreset::HDAB: return hdabVectors;
    case StainPreset::HED: return hedVectors;
    case StainPreset::Custom:
    default: return m_customVectors;
    }
}

void StainSeparation::setBackground(double background)
{
    // Written so NaN fails too. Below 1 is refused because intensities are
    // clamped to at least 1 before dividing by I0, so every OD would be 0.
    if (!(background == 0. || background >= 1.) || !std::isfinite(background)) {
        RAISE_RUNTIME_ERROR << "StainSeparation: the background intensity must be a finite value >= 1,"
                               " or 0 for auto; received " << background;
    }
    m_background = background;
}

int StainSeparation::outputChannelCount() const
{
    return static_cast<int>(getStainVectors().size()) + (m_residual ? 1 : 0);
}

std::shared_ptr<TransformationEx> StainSeparation::bindToSource(
    const CVScene& source, const std::vector<DataType>& channelDataTypes, const ColorProfile&) const
{
    // channelDataTypes, not the origin scene: they describe the blocks this
    // stage will actually be handed, whatever came before it in the chain.
    if (channelDataTypes.size() != 3) {
        RAISE_RUNTIME_ERROR << "StainSeparation: expected a 3 channel RGB image, received "
                            << channelDataTypes.size() << " channels";
    }
    const DataType dataType = channelDataTypes[0];
    for (const DataType channelType : channelDataTypes) {
        if (channelType != dataType) {
            RAISE_RUNTIME_ERROR << "StainSeparation: expected three channels of one data type, found "
                                << channelDataTypes[0] << ", " << channelDataTypes[1] << ", "
                                << channelDataTypes[2];
        }
    }
    // DT_Float32 is refused rather than guessed at: a preceding ColorManagement
    // gives LinearRGB, Lab and XYZ the same signature, and none of them is the
    // encoded RGB the stain vectors were measured in.
    if (dataType != DataType::DT_Byte && dataType != DataType::DT_UInt16) {
        RAISE_RUNTIME_ERROR << "StainSeparation: expected DT_Byte or DT_UInt16 channels, found "
                            << dataType;
    }

    const std::vector<std::string> names = getStainNames();
    const std::vector<Vector3> vectors = getStainVectors();
    if (vectors.size() != 2 && vectors.size() != 3) {
        RAISE_RUNTIME_ERROR << "StainSeparation: the custom preset is selected but no custom stains"
                               " were supplied";
    }
    if (m_residual && vectors.size() == 3) {
        RAISE_RUNTIME_ERROR << "StainSeparation: a residual channel only exists for a two-stain"
                               " matrix; this one has three stains";
    }
    for (size_t stain = 0; stain < vectors.size(); ++stain) {
        if (names[stain].empty()) {
            RAISE_RUNTIME_ERROR << "StainSeparation: stain " << stain << " has an empty name";
        }
        const Vector3& v = vectors[stain];
        for (const double component : v) {
            // Written so NaN fails too.
            if (!(component >= 0.) || !std::isfinite(component)) {
                RAISE_RUNTIME_ERROR << "StainSeparation: stain '" << names[stain]
                                    << "' has a negative or non-finite component " << component;
            }
        }
        if (v[0] == 0. && v[1] == 0. && v[2] == 0.) {
            RAISE_RUNTIME_ERROR << "StainSeparation: stain '" << names[stain] << "' has a zero vector";
        }
    }

    auto bound = std::make_shared<StainSeparation>(*this);

    std::vector<Vector3> rows;
    for (const Vector3& v : vectors) {
        rows.push_back(normalise(v));
    }
    if (rows.size() == 2) {
        // The ImageJ complement, so the residual matches ImageJ's third channel.
        // It cannot come out zero: the squared components of two unit vectors
        // sum to 2 over three channels, so at least one channel stays below 1.
        Vector3 complement;
        for (int c = 0; c < 3; ++c) {
            const double used = rows[0][c] * rows[0][c] + rows[1][c] * rows[1][c];
            complement[c] = used > 1. ? 0. : std::sqrt(1. - used);
        }
        rows.push_back(normalise(complement));
    }
    for (int row = 0; row < 3; ++row) {
        for (int c = 0; c < 3; ++c) {
            bound->m_matrix(row, c) = rows[row][c];
        }
    }
    if (std::abs(cv::determinant(bound->m_matrix)) < singularThreshold) {
        RAISE_RUNTIME_ERROR << "StainSeparation: the stain matrix is singular; the stain vectors must"
                               " be linearly independent";
    }
    const cv::Matx33d inverse = bound->m_matrix.inv();

    // C = OD . M^-1 with OD a row vector, so amount j is OD dotted with column j
    // of M^-1; cv::transform multiplies a column vector, so column j becomes
    // row j. OD = -ln(I/I0) / ln(10) folds the sign and base in.
    const int outputs = outputChannelCount();
    const double scale = -1. / std::log(10.);
    // A fresh buffer: the copy above shares the header and data of m_projection.
    bound->m_projection = cv::Mat(outputs, 3, CV_32F);
    for (int j = 0; j < outputs; ++j) {
        for (int c = 0; c < 3; ++c) {
            bound->m_projection.at<float>(j, c) = static_cast<float>(scale * inverse(c, j));
        }
    }

    double background = m_background;
    std::string origin = "explicit";
    if (background == 0.) {
        origin = "auto, full range";
        background = 65535.;
        if (dataType == DataType::DT_Byte) {
            background = 255.;
        }
        else if (source.getNumChannels() == 3
                 && source.getChannelDataType(0) == dataType
                 && source.getChannelDataType(1) == dataType
                 && source.getChannelDataType(2) == dataType) {
            // Most 16-bit brightfield is 10-14 bit; assuming 65535 for 12-bit
            // data would add ~1.2 OD to every pixel. The origin's bits only
            // describe these blocks if nothing earlier changed the type.
            const int bits = source.getChannelSignificantBits(0);
            if (bits >= 9 && bits <= 16
                && source.getChannelSignificantBits(1) == bits
                && source.getChannelSignificantBits(2) == bits) {
                background = static_cast<double>((1 << bits) - 1);
                origin = "auto, " + std::to_string(bits) + " significant bits";
            }
        }
    }
    bound->m_resolvedBackground = background;
    SLIDEIO_LOG(INFO) << "StainSeparation: background I0=" << background << " (" << origin << ")";
    bound->m_bound = true;
    return bound;
}

std::vector<DataType> StainSeparation::computeChannelDataTypes(const std::vector<DataType>&) const
{
    return std::vector<DataType>(outputChannelCount(), DataType::DT_Float32);
}

std::vector<std::string> StainSeparation::computeChannelNames(const std::vector<std::string>&) const
{
    std::vector<std::string> names = getStainNames();
    if (m_residual) {
        names.push_back(residualName);
    }
    return names;
}

ColorProfile StainSeparation::computeColorProfile(const ColorProfile&) const
{
    // Stain amounts are not a colour space.
    return ColorProfile();
}

void StainSeparation::applyTransformation(const cv::Mat& block, cv::OutputArray transformedBlock) const
{
    if (!m_bound) {
        RAISE_RUNTIME_ERROR << "StainSeparation: applied without being bound to a source";
    }
    // clamp(I, 1, I0) / I0 == clamp(I / I0, 1 / I0, 1).
    cv::Mat ratio;
    block.convertTo(ratio, CV_32F, 1. / m_resolvedBackground);
    cv::max(ratio, 1. / m_resolvedBackground, ratio);
    cv::min(ratio, 1., ratio);
    cv::log(ratio, ratio);
    cv::transform(ratio, transformedBlock, m_projection);
}
