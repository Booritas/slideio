// This file is part of slideio project.
// It is subject to the license terms in the LICENSE file found in the top-level directory
// of this distribution and at http://slideio.com/license.html.
#pragma once
#include "slideio/transformer/transformer_def.hpp"
#include "slideio/transformer/transformationwrapper.hpp"
#include "slideio/transformer/stainpreset.hpp"
#include <array>
#include <memory>
#include <string>
#include <vector>

#if defined(_MSC_VER)
#pragma warning( push )
#pragma warning(disable: 4275 4251)
#endif


namespace slideio
{
    class StainSeparation;
    enum class TransformationType;

    /**@brief separates brightfield RGB into per-stain amounts (colour deconvolution).
     *
     * The method is Ruifrok and Johnston's. For each pixel with channel
     * intensities I = (R, G, B) and background (white-level) intensity I0:
     *
     *   1. optical density  OD_c = -log10( clamp(I_c, 1, I0) / I0 ), per channel
     *      (the lower clamp of 1 only avoids log(0));
     *   2. stain amounts    C = OD * M^-1, where M has one unit-length OD vector
     *      per row -- the stains, and for a two-stain matrix a third,
     *      complementary row built the ImageJ way;
     *   3. the stain channels of C are returned as DT_Float32, in matrix order,
     *      named after the stains, and never clamped: a negative amount means
     *      the pixel lies off the stain plane.
     *
     * The optional residual channel ("Residual", appended last, two-stain
     * matrices only) is the amount along the complementary row.
     *
     * Input must be three channels of DT_Byte or DT_UInt16, used as encoded
     * (no sRGB linearisation). I0 is 0 (auto: 255 for 8-bit; 2^bits-1 for 16-bit
     * data whose significant bits are known, else 65535) or an explicit value
     * >= 1. Every configuration error is reported when the transformed scene is
     * constructed, not on the first tile read.
     *
     * Relation to other tools. The matrices match ImageJ's Colour
     * Deconvolution; the OD formula is plain base-10 optical density. The
     * numbers are not equal to other tools' output, by design:
     *   - ImageJ rescales OD to an 8-bit 0-255 display range and offsets
     *     intensities by one; its numbers are a monotone rescaling of ours.
     *   - scikit-image rgb2hed divides OD by 6 (log(x)/log(1e-6)), works on
     *     [0, 1] input, does not normalise rows, uses its own HED matrix, and
     *     in recent versions clamps negative amounts to zero.*/
    class SLIDEIO_TRANSFORMER_EXPORTS StainSeparationWrap : public TransformationWrapper
    {
    public:
        StainSeparationWrap(const StainSeparationWrap& other)
            : TransformationWrapper(other),
              m_filter(other.m_filter) {
        }

        StainSeparationWrap(StainSeparationWrap&& other) noexcept
            : TransformationWrapper(std::move(other)),
              m_filter(std::move(other.m_filter)) {
        }

        StainSeparationWrap& operator=(const StainSeparationWrap& other) {
            if (this == &other)
                return *this;
            TransformationWrapper::operator =(other);
            m_filter = other.m_filter;
            return *this;
        }

        StainSeparationWrap& operator=(StainSeparationWrap&& other) noexcept {
            if (this == &other)
                return *this;
            TransformationWrapper::operator =(std::move(other));
            m_filter = std::move(other.m_filter);
            return *this;
        }

        StainSeparationWrap();
        StainSeparationWrap(const StainSeparation& filter);
        StainPreset getPreset() const;
        /**@brief selects a preset; custom stains set earlier are kept.*/
        void setPreset(StainPreset preset);
        /**@brief supplies 2 or 3 named OD vectors and selects Custom.*/
        void setCustomStains(const std::vector<std::string>& names,
                             const std::vector<std::array<double, 3>>& vectors);
        std::vector<std::string> getStainNames() const;
        std::vector<std::array<double, 3>> getStainVectors() const;
        bool getResidual() const;
        void setResidual(bool residual);
        /**@brief background intensity I0; 0 means auto, otherwise >= 1.*/
        double getBackground() const;
        void setBackground(double background);
        TransformationType getType() const override;
        std::shared_ptr<StainSeparation> getFilter() const;
    private:
        std::shared_ptr<StainSeparation> m_filter;
    };
}

#if defined(_MSC_VER)
#pragma warning( pop )
#endif
