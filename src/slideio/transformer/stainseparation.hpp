// This file is part of slideio project.
// It is subject to the license terms in the LICENSE file found in the top-level directory
// of this distribution and at http://slideio.com/license.html.
#pragma once
#include <array>
#include <memory>
#include <string>
#include <vector>
#include <opencv2/core.hpp>
#include "slideio/transformer/transformer_def.hpp"
#include "slideio/transformer/transformationex.hpp"
#include "slideio/transformer/transformationtype.hpp"
#include "slideio/transformer/stainpreset.hpp"
#include "slideio/core/colorprofile.hpp"

namespace slideio
{
    /**@brief separates brightfield RGB into per-stain amounts (colour deconvolution).
     *
     * Ruifrok and Johnston's method: each pixel's optical density
     * OD_c = -log10(clamp(I_c, 1, I0) / I0) is multiplied by the inverse of the
     * stain matrix M, whose rows are the unit-length OD vectors of the stains.
     * A two-stain matrix gets a third, complementary row built the ImageJ way,
     * and the amount along it is the optional "Residual" channel.
     *
     * The output is one DT_Float32 channel per stain, never clamped: a negative
     * amount means the pixel lies off the stain plane, which is information a
     * caller may want and clamping would hide.
     *
     * Binds only to three channels of DT_Byte or of DT_UInt16, used as encoded
     * (no sRGB linearisation -- the published vectors were derived that way).
     * Every configuration error is raised at bind time, so applyTransformation
     * never has to. The bound copy holds the resolved background and the
     * inverted matrix and is immutable, so apply is const and re-entrant.*/
    class SLIDEIO_TRANSFORMER_EXPORTS StainSeparation : public TransformationEx
    {
    public:
        StainSeparation();
        StainSeparation(const StainSeparation& other) = default;
        StainSeparation& operator=(const StainSeparation& other) = default;

        StainPreset getPreset() const { return m_preset; }
        /**@brief selects a preset. Custom stains set earlier are kept, so
         * selecting Custom again brings them back.*/
        void setPreset(StainPreset preset) { m_preset = preset; }
        /**@brief supplies 2 or 3 named OD vectors and selects Custom.
         *
         * Only the counts are checked here; the vectors and names themselves
         * are validated at bind time with the rest of the configuration.*/
        void setCustomStains(const std::vector<std::string>& names,
                             const std::vector<std::array<double, 3>>& vectors);
        /**@brief the stain names of the selected preset (or the custom ones). */
        std::vector<std::string> getStainNames() const;
        /**@brief the stain vectors as configured, before normalisation. */
        std::vector<std::array<double, 3>> getStainVectors() const;
        bool getResidual() const { return m_residual; }
        void setResidual(bool residual) { m_residual = residual; }
        /**@brief the configured background intensity I0; 0 means auto, and an
         * explicit value must be >= 1 (anything else throws immediately).*/
        double getBackground() const { return m_background; }
        void setBackground(double background);
        /**@brief the I0 a bound copy separates with; 0 on an unbound object. */
        double getResolvedBackground() const { return m_resolvedBackground; }
        /**@brief the bound, row-normalised stain matrix M (complement row
         * included); the zero matrix on an unbound object.*/
        cv::Matx33d getMatrix() const { return m_matrix; }

        std::shared_ptr<TransformationEx> bindToSource(
            const CVScene& source, const std::vector<DataType>& channelDataTypes,
            const ColorProfile& sourceProfile) const override;
        std::vector<DataType> computeChannelDataTypes(const std::vector<DataType>& channels) const override;
        std::vector<std::string> computeChannelNames(const std::vector<std::string>& names) const override;
        ColorProfile computeColorProfile(const ColorProfile& input) const override;
        void applyTransformation(const cv::Mat& block, cv::OutputArray transformedBlock) const override;
    private:
        int outputChannelCount() const;

        StainPreset m_preset = StainPreset::HE;
        std::vector<std::string> m_customNames;
        std::vector<std::array<double, 3>> m_customVectors;
        bool m_residual = false;
        double m_background = 0.;
        // Set only on a bound copy.
        bool m_bound = false;
        double m_resolvedBackground = 0.;
        cv::Matx33d m_matrix = cv::Matx33d::zeros();
        // Maps the logarithm of I/I0 straight to the output amounts: the first
        // outputChannelCount() columns of M^-1, transposed into the row layout
        // cv::transform wants and scaled by -1/ln(10).
        cv::Mat m_projection;
    };
}
