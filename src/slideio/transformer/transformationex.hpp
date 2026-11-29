// This file is part of slideio project.
// It is subject to the license terms in the LICENSE file found in the top-level directory
// of this distribution and at http://slideio.com/license.html.
#pragma once
#include <vector>
#include <string>
#include <memory>
#include <opencv2/core.hpp>

#include "slideio/transformer/transformer_def.hpp"
#include "slideio/transformer/transformation.hpp"
#include "slideio/core/colorprofile.hpp"


namespace slideio
{
    enum class DataType;
    enum class TransformationType;
    class CVScene;
    class SLIDEIO_TRANSFORMER_EXPORTS TransformationEx : public Transformation
    {
    public:
        TransformationEx(const TransformationEx& other)
            : Transformation(other),
              m_type(other.m_type) {
        }

        TransformationEx(TransformationEx&& other) noexcept
            : Transformation(std::move(other)),
              m_type(other.m_type) {
        }

        TransformationEx& operator=(const TransformationEx& other) {
            if (this == &other)
                return *this;
            Transformation::operator =(other);
            m_type = other.m_type;
            return *this;
        }

        TransformationEx& operator=(TransformationEx&& other) noexcept {
            if (this == &other)
                return *this;
            Transformation::operator =(std::move(other));
            m_type = other.m_type;
            return *this;
        }

        TransformationEx();
        virtual ~TransformationEx() = default;
        TransformationType getType() const override {
            return m_type;
        }
        virtual std::vector<DataType> computeChannelDataTypes(const std::vector<DataType>& channels) const;
        /**@brief the channel names of the blocks this transformation produces.
         *
         * The sibling of computeChannelDataTypes(): the chain accumulates it so
         * the scene can name its output channels. The default passes the names
         * through unchanged, which is right for every transformation that keeps
         * its channels (a blur). A transformation that changes the channel
         * count -- gray or Canny dropping to one channel, a stain separation
         * creating new ones -- overrides it, and must return exactly as many
         * names as computeChannelDataTypes() returns types: TransformerScene
         * refuses a mismatch at bind time. */
        virtual std::vector<std::string> computeChannelNames(const std::vector<std::string>& names) const;
        virtual int getInflationValue() const;
        virtual void applyTransformation(const cv::Mat& block, cv::OutputArray transformedBlock) const = 0;

        /**@brief returns a copy of this transformation specialised to its input.
         *
         * The default returns nullptr, meaning the transformation needs no
         * binding and is used as-is; it does not touch its arguments. A
         * transformation whose behaviour depends on the image it will receive
         * -- colour management on the source ICC profile, stain normalisation
         * on source statistics -- overrides it and returns a new, fully
         * prepared object.
         *
         * A bound copy rather than mutation of this, so one configuration object
         * stays reusable across many scenes instead of becoming last-bind-wins.
         *
         * channelDataTypes and sourceProfile describe the blocks this
         * transformation will actually be handed, NOT the file on disk: in a
         * chain they are the state the transformations before it produce,
         * accumulated through computeChannelDataTypes() and
         * computeColorProfile(). Validate against them, never against source --
         * which is the origin scene throughout the chain and, for anything but
         * the first element, describes an image nobody will see. Getting that
         * wrong is what lets a rejection that belongs at bind time escape to
         * the first tile read instead.*/
        virtual std::shared_ptr<TransformationEx> bindToSource(
            const CVScene& source, const std::vector<DataType>& channelDataTypes,
            const ColorProfile& sourceProfile) const {
            return nullptr;
        }

        /**@brief lets a bound transformation amend the colour profile its scene reports.
         *
         * Provenance, and only provenance. The default returns the input
         * unchanged. Colour management overrides it to record that it
         * substituted an assumed sRGB profile, so a caller can tell a real
         * correction from an assumed one without knowing which transformation
         * performed it. It answers "what was this scene's colour described by",
         * which is a question about the input, so it deliberately keeps naming
         * the source profile after the pixels have been converted.
         *
         * NOT the profile of the blocks this transformation produces -- see
         * computeColorProfile() for that. Feeding this one to the next
         * transformation's bindToSource() is how [ColorManagement(sRGB),
         * ColorManagement(Lab)] came to build its second stage against the
         * original scanner profile while being handed pixels that were already
         * sRGB, and convert them wrongly without failing.*/
        virtual ColorProfile amendColorProfile(const ColorProfile& input) const {
            return input;
        }

        /**@brief the colour profile describing the blocks this transformation produces.
         *
         * The sibling of computeChannelDataTypes(), and used the same way: the
         * chain accumulates it to work out what each transformation will
         * actually receive. The default returns the input unchanged, which is
         * right for every transformation that does not touch colour -- a blur
         * leaves the pixels in whatever space it found them.
         *
         * Distinct from amendColorProfile() because the two answer different
         * questions and a colour conversion is exactly where the answers
         * diverge: after converting to sRGB, the profile the scene reports is
         * still the scanner's (that is what its colour meant), while the
         * profile describing its blocks is sRGB.*/
        virtual ColorProfile computeColorProfile(const ColorProfile& input) const {
            return input;
        }
    protected:
        TransformationType m_type;
    };
}
