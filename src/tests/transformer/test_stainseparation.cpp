// This file is part of slideio project.
// It is subject to the license terms in the LICENSE file found in the top-level directory
// of this distribution and at http://slideio.com/license.html.
#include <gtest/gtest.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <list>
#include <memory>
#include <string>
#include <tuple>
#include <vector>
#include <opencv2/imgproc.hpp>
#include "tests/testlib/testscene.hpp"
#include "slideio/core/exceptions.hpp"
#include "slideio/imagetools/icctransform.hpp"
#include "slideio/transformer/stainseparation.hpp"
#include "slideio/transformer/transformerscene.hpp"
#include "slideio/transformer/stainseparationwrap.hpp"
#include "slideio/transformer/transformer.hpp"
#include "slideio/transformer/transformations.hpp"
#include "slideio/transformer/colormanagement.hpp"
#include "slideio/slideio/slideio.hpp"
#include "slideio/slideio/scene.hpp"
#include "slideio/slideio/sceneinternal.hpp"
#include "slideio/core/cvscene.hpp"
#include "slideio/core/levelinfo.hpp"
#include "tests/testlib/testtools.hpp"

using namespace slideio;

namespace
{
    using Vector3 = std::array<double, 3>;

    // Serves one fixed image for any request, resized to the requested size, so a
    // test controls the exact pixels the transformation is handed. The data types
    // can also be given without an image, for scenes that are only ever bound.
    class MatScene : public TestScene
    {
    public:
        explicit MatScene(const cv::Mat& image, const std::vector<int>& significantBits = {})
            : m_image(image) {
            setRect(cv::Rect(0, 0, image.cols, image.rows));
            const DataType type = image.depth() == CV_16U ? DataType::DT_UInt16 : DataType::DT_Byte;
            m_types.assign(image.channels(), type);
            setChannelSignificantBits(significantBits);
        }
        explicit MatScene(const std::vector<DataType>& types) : m_types(types) {}

        int getNumChannels() const override { return static_cast<int>(m_types.size()); }
        DataType getChannelDataType(int channel) const override { return m_types[channel]; }

        void readResampledBlockChannelsEx(const cv::Rect&, const cv::Size& blockSize,
            const std::vector<int>& componentIndices, int, int, cv::OutputArray output) override {
            cv::Mat resized;
            cv::resize(m_image, resized, blockSize, 0, 0, cv::INTER_NEAREST);
            if (componentIndices.empty()) {
                resized.copyTo(output);
                return;
            }
            std::vector<cv::Mat> channels;
            cv::split(resized, channels);
            std::vector<cv::Mat> selected;
            for (const int index : componentIndices) {
                selected.push_back(channels[index]);
            }
            cv::merge(selected, output);
        }
    private:
        cv::Mat m_image;
        std::vector<DataType> m_types;
    };

    std::shared_ptr<TransformerScene> wrap(const std::shared_ptr<CVScene>& origin,
                                           const std::shared_ptr<StainSeparation>& filter)
    {
        return std::make_shared<TransformerScene>(origin, std::list<std::shared_ptr<Transformation>>{ filter });
    }

    cv::Mat readAll(const std::shared_ptr<CVScene>& scene)
    {
        const cv::Rect rect = scene->getRect();
        cv::Mat block;
        scene->readResampledBlockChannelsEx(rect, rect.size(), {}, 0, 0, block);
        return block;
    }

    // Separates a single-pixel image and returns that pixel's amounts.
    std::vector<float> separatePixel(const cv::Mat& pixel, const std::shared_ptr<StainSeparation>& filter,
                                     const std::vector<int>& significantBits = {})
    {
        auto scene = wrap(std::make_shared<MatScene>(pixel, significantBits), filter);
        const cv::Mat block = readAll(scene);
        EXPECT_EQ(CV_32F, block.depth());
        std::vector<float> amounts(block.channels());
        for (int channel = 0; channel < block.channels(); ++channel) {
            amounts[channel] = block.ptr<float>(0)[channel];
        }
        return amounts;
    }

    cv::Mat bytePixel(int r, int g, int b)
    {
        return cv::Mat(1, 1, CV_8UC3, cv::Scalar(r, g, b));
    }

    Vector3 normalised(const Vector3& v)
    {
        const double length = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
        return { v[0] / length, v[1] / length, v[2] / length };
    }

    // I = round(I0 * 10^-(C . M)), one pixel per amount set, computed from the
    // stain vectors as published rather than from anything the filter exposes.
    cv::Mat synthesise(const std::vector<Vector3>& vectors, const std::vector<std::vector<double>>& amounts,
                       double background, int depth)
    {
        cv::Mat image(1, static_cast<int>(amounts.size()), CV_MAKETYPE(depth, 3));
        for (size_t pixel = 0; pixel < amounts.size(); ++pixel) {
            for (int c = 0; c < 3; ++c) {
                double od = 0;
                for (size_t stain = 0; stain < vectors.size(); ++stain) {
                    od += amounts[pixel][stain] * normalised(vectors[stain])[c];
                }
                const double value = std::round(background * std::pow(10., -od));
                if (depth == CV_8U) {
                    image.ptr<uint8_t>(0)[pixel * 3 + c] = static_cast<uint8_t>(value);
                }
                else {
                    image.ptr<uint16_t>(0)[pixel * 3 + c] = static_cast<uint16_t>(value);
                }
            }
        }
        return image;
    }

    void expectRoundTrip(const std::shared_ptr<StainSeparation>& filter, const std::vector<Vector3>& vectors)
    {
        std::vector<std::vector<double>> amounts{ { 0.5, 0.2, 0.3 }, { 0.2, 0.4, 0.1 }, { 0.05, 0.1, 0.0 } };
        for (auto& set : amounts) {
            set.resize(vectors.size());
        }
        struct Case { int depth; double background; double tolerance; std::vector<int> bits; };
        const Case cases[] = {
            { CV_8U, 255., 0.02, {} },
            { CV_16U, 65535., 0.001, { 16, 16, 16 } },
        };
        for (const Case& test : cases) {
            SCOPED_TRACE(test.depth == CV_8U ? "uint8" : "uint16");
            const cv::Mat image = synthesise(vectors, amounts, test.background, test.depth);
            auto scene = wrap(std::make_shared<MatScene>(image, test.bits), filter);
            const cv::Mat block = readAll(scene);
            ASSERT_EQ(CV_32F, block.depth());
            ASSERT_EQ(static_cast<int>(vectors.size()), block.channels());
            for (size_t pixel = 0; pixel < amounts.size(); ++pixel) {
                for (size_t stain = 0; stain < vectors.size(); ++stain) {
                    EXPECT_NEAR(amounts[pixel][stain], block.ptr<float>(0)[pixel * vectors.size() + stain],
                                test.tolerance) << "pixel " << pixel << " stain " << stain;
                }
            }
        }
    }

    const std::vector<Vector3> heVectors{ { 0.644211, 0.716556, 0.266844 }, { 0.092789, 0.954111, 0.283111 } };
    const std::vector<Vector3> hdabVectors{ { 0.650, 0.704, 0.286 }, { 0.268, 0.570, 0.776 } };
    const std::vector<Vector3> hedVectors{ { 0.650, 0.704, 0.286 }, { 0.072, 0.990, 0.105 },
                                           { 0.268, 0.570, 0.776 } };

    std::shared_ptr<StainSeparation> withPreset(StainPreset preset, bool residual = false)
    {
        auto filter = std::make_shared<StainSeparation>();
        filter->setPreset(preset);
        filter->setResidual(residual);
        return filter;
    }

    std::shared_ptr<StainSeparation> withCustom(const std::vector<std::string>& names,
                                                const std::vector<Vector3>& vectors, bool residual = false)
    {
        auto filter = std::make_shared<StainSeparation>();
        filter->setCustomStains(names, vectors);
        filter->setResidual(residual);
        return filter;
    }

    double resolvedBackground(const StainSeparation& filter, const CVScene& scene,
                              const std::vector<DataType>& types)
    {
        std::shared_ptr<TransformationEx> bound = filter.bindToSource(scene, types, ColorProfile());
        auto separation = std::dynamic_pointer_cast<StainSeparation>(bound);
        EXPECT_NE(nullptr, separation.get());
        return separation ? separation->getResolvedBackground() : -1.;
    }

    const std::vector<DataType> bytes3{ DataType::DT_Byte, DataType::DT_Byte, DataType::DT_Byte };
    const std::vector<DataType> words3{ DataType::DT_UInt16, DataType::DT_UInt16, DataType::DT_UInt16 };
}

TEST(StainSeparation, defaults)
{
    StainSeparation filter;
    EXPECT_EQ(TransformationType::StainSeparation, filter.getType());
    EXPECT_EQ(StainPreset::HE, filter.getPreset());
    EXPECT_FALSE(filter.getResidual());
    EXPECT_EQ(0., filter.getBackground());
    EXPECT_EQ(0., filter.getResolvedBackground());
    EXPECT_EQ((std::vector<std::string>{ "Hematoxylin", "Eosin" }), filter.getStainNames());
    EXPECT_EQ(heVectors, filter.getStainVectors());
    EXPECT_EQ(0, filter.getInflationValue());
    EXPECT_EQ(cv::Matx33d::zeros(), filter.getMatrix());
}

TEST(StainSeparation, channelsPerPreset)
{
    struct Case { StainPreset preset; bool residual; std::vector<std::string> names; };
    const Case cases[] = {
        { StainPreset::HE, false, { "Hematoxylin", "Eosin" } },
        { StainPreset::HE, true, { "Hematoxylin", "Eosin", "Residual" } },
        { StainPreset::HDAB, false, { "Hematoxylin", "DAB" } },
        { StainPreset::HDAB, true, { "Hematoxylin", "DAB", "Residual" } },
        { StainPreset::HED, false, { "Hematoxylin", "Eosin", "DAB" } },
    };
    for (const Case& test : cases) {
        auto scene = wrap(std::make_shared<MatScene>(bytePixel(200, 150, 180)), withPreset(test.preset, test.residual));
        ASSERT_EQ(static_cast<int>(test.names.size()), scene->getNumChannels());
        for (int channel = 0; channel < scene->getNumChannels(); ++channel) {
            EXPECT_EQ(test.names[channel], scene->getChannelName(channel));
            EXPECT_EQ(DataType::DT_Float32, scene->getChannelDataType(channel));
        }
        EXPECT_EQ(static_cast<int>(test.names.size()), readAll(scene).channels());
    }
}

TEST(StainSeparation, customStainsAreNamedAndSelectCustom)
{
    auto filter = withCustom({ "Alpha", "Beta" }, { { 0.9, 0.1, 0.3 }, { 0.1, 0.9, 0.3 } }, true);
    EXPECT_EQ(StainPreset::Custom, filter->getPreset());
    EXPECT_EQ((std::vector<Vector3>{ { 0.9, 0.1, 0.3 }, { 0.1, 0.9, 0.3 } }), filter->getStainVectors());
    auto scene = wrap(std::make_shared<MatScene>(bytePixel(200, 150, 180)), filter);
    ASSERT_EQ(3, scene->getNumChannels());
    EXPECT_EQ("Alpha", scene->getChannelName(0));
    EXPECT_EQ("Beta", scene->getChannelName(1));
    EXPECT_EQ("Residual", scene->getChannelName(2));
}

TEST(StainSeparation, roundTripHE)
{
    expectRoundTrip(withPreset(StainPreset::HE), heVectors);
}

TEST(StainSeparation, roundTripHDAB)
{
    expectRoundTrip(withPreset(StainPreset::HDAB), hdabVectors);
}

TEST(StainSeparation, roundTripHED)
{
    expectRoundTrip(withPreset(StainPreset::HED), hedVectors);
}

TEST(StainSeparation, roundTripCustom)
{
    const std::vector<Vector3> vectors{ { 0.9, 0.1, 0.3 }, { 0.1, 0.9, 0.3 } };
    expectRoundTrip(withCustom({ "Alpha", "Beta" }, vectors), vectors);
}

TEST(StainSeparation, complementRowMatchesImageJ)
{
    StainSeparation filter;
    auto bound = std::dynamic_pointer_cast<StainSeparation>(
        filter.bindToSource(MatScene(bytes3), bytes3, ColorProfile()));
    ASSERT_NE(nullptr, bound.get());
    const cv::Matx33d m = bound->getMatrix();
    EXPECT_NEAR(0.6360, m(2, 0), 1e-3);
    EXPECT_NEAR(0.0, m(2, 1), 1e-3);
    EXPECT_NEAR(0.7717, m(2, 2), 1e-3);
    // The stain rows are the preset vectors at unit length.
    for (int stain = 0; stain < 2; ++stain) {
        const Vector3 expected = normalised(heVectors[stain]);
        for (int c = 0; c < 3; ++c) {
            EXPECT_NEAR(expected[c], m(stain, c), 1e-9);
        }
    }
    // The bound copy still reports the configuration, un-normalised.
    EXPECT_EQ(heVectors, bound->getStainVectors());
    // Binding returned a copy; the configured object is untouched.
    EXPECT_EQ(cv::Matx33d::zeros(), filter.getMatrix());
}

TEST(StainSeparation, complementRowMatchesImageJForHDAB)
{
    // By hand from the spec rule: normalise the two vectors, complement_c =
    // sqrt(1 - h_c^2 - d_c^2), then normalise. H = (0.65003, 0.70403, 0.28601),
    // D = (0.26815, 0.57031, 0.77643) gives (0.50556, 0.17910, 0.31536) under
    // the root and, over its length 1.00001, (0.7110, 0.4232, 0.5616).
    auto filter = withPreset(StainPreset::HDAB);
    auto bound = std::dynamic_pointer_cast<StainSeparation>(
        filter->bindToSource(MatScene(bytes3), bytes3, ColorProfile()));
    ASSERT_NE(nullptr, bound.get());
    const cv::Matx33d m = bound->getMatrix();
    EXPECT_NEAR(0.7110, m(2, 0), 1e-3);
    EXPECT_NEAR(0.4232, m(2, 1), 1e-3);
    EXPECT_NEAR(0.5616, m(2, 2), 1e-3);
}

TEST(StainSeparation, roundTripTwelveBitWithColour)
{
    // Non-white 12-bit pixels under the auto background (4095, from the
    // significant bits), not the 65535 a plain uint16 would assume.
    const std::vector<std::vector<double>> amounts{ { 0.5, 0.2 } };
    const cv::Mat image = synthesise(heVectors, amounts, 4095., CV_16U);
    const std::vector<float> got = separatePixel(image, withPreset(StainPreset::HE), { 12, 12, 12 });
    ASSERT_EQ(2u, got.size());
    EXPECT_NEAR(0.5, got[0], 0.002);
    EXPECT_NEAR(0.2, got[1], 0.002);
}

TEST(StainSeparation, rebindDoesNotAliasProjection)
{
    // A bound copy is itself configurable. Rebinding it after a preset change
    // must not rewrite the projection the first bound copy applies.
    const cv::Mat pixel = bytePixel(100, 150, 200);
    auto first = std::dynamic_pointer_cast<StainSeparation>(
        withPreset(StainPreset::HE)->bindToSource(MatScene(bytes3), bytes3, ColorProfile()));
    ASSERT_NE(nullptr, first.get());
    cv::Mat before;
    first->applyTransformation(pixel, before);

    first->setPreset(StainPreset::HDAB);
    auto second = first->bindToSource(MatScene(bytes3), bytes3, ColorProfile());
    ASSERT_NE(nullptr, second.get());

    cv::Mat after;
    first->applyTransformation(pixel, after);
    ASSERT_EQ(before.channels(), after.channels());
    for (int c = 0; c < before.channels(); ++c) {
        EXPECT_EQ(before.ptr<float>(0)[c], after.ptr<float>(0)[c]);
    }
}

TEST(StainSeparation, whiteIsZero)
{
    for (float amount : separatePixel(bytePixel(255, 255, 255), withPreset(StainPreset::HE, true))) {
        EXPECT_NEAR(0.f, amount, 1e-6);
    }
    // 12-bit white under the auto background.
    const cv::Mat white12(1, 1, CV_16UC3, cv::Scalar(4095, 4095, 4095));
    for (float amount : separatePixel(white12, withPreset(StainPreset::HED), { 12, 12, 12 })) {
        EXPECT_NEAR(0.f, amount, 1e-6);
    }
    // Brighter than an explicit background clamps to OD 0.
    auto filter = withPreset(StainPreset::HE, true);
    filter->setBackground(200.);
    for (float amount : separatePixel(bytePixel(230, 230, 230), filter)) {
        EXPECT_NEAR(0.f, amount, 1e-6);
    }
}

TEST(StainSeparation, blackIsFinite)
{
    // I = 0 clamps to 1, so OD is log10(255) in every channel rather than infinity.
    const std::vector<float> amounts = separatePixel(bytePixel(0, 0, 0), withPreset(StainPreset::HE, true));
    ASSERT_EQ(3u, amounts.size());
    for (float amount : amounts) {
        EXPECT_TRUE(std::isfinite(amount));
    }
    EXPECT_GT(amounts[0], 0.f);
    EXPECT_GT(amounts[1], 0.f);
}

TEST(StainSeparation, negativeAmountsAreNotClamped)
{
    // A cyan pixel: optical density in red only, which the HE plane can only
    // explain with negative eosin. By hand from the formula:
    // OD = (log10(255/100), 0, 0); C = OD . M^-1 = (0.7672, -0.5760).
    const std::vector<float> amounts = separatePixel(bytePixel(100, 255, 255), withPreset(StainPreset::HE));
    ASSERT_EQ(2u, amounts.size());
    EXPECT_NEAR(0.7672, amounts[0], 1e-3);
    EXPECT_NEAR(-0.5760, amounts[1], 1e-3);
}

TEST(StainSeparation, autoBackground)
{
    StainSeparation filter;
    EXPECT_EQ(255., resolvedBackground(filter, MatScene(bytes3), bytes3));

    MatScene twelveBit(words3);
    twelveBit.setChannelSignificantBits({ 12, 12, 12 });
    EXPECT_EQ(4095., resolvedBackground(filter, twelveBit, words3));

    MatScene mixedBits(words3);
    mixedBits.setChannelSignificantBits({ 12, 12, 14 });
    EXPECT_EQ(65535., resolvedBackground(filter, mixedBits, words3));

    MatScene noBits(words3);
    EXPECT_EQ(65535., resolvedBackground(filter, noBits, words3));

    MatScene eightBitsInWords(words3);
    eightBitsInWords.setChannelSignificantBits({ 8, 8, 8 });
    EXPECT_EQ(65535., resolvedBackground(filter, eightBitsInWords, words3));

    // Something earlier in the chain changed the type, so the origin's bits no
    // longer describe the blocks.
    MatScene byteOrigin(bytes3);
    byteOrigin.setChannelSignificantBits({ 12, 12, 12 });
    EXPECT_EQ(65535., resolvedBackground(filter, byteOrigin, words3));

    StainSeparation explicitBackground;
    explicitBackground.setBackground(1000.);
    EXPECT_EQ(1000., resolvedBackground(explicitBackground, twelveBit, words3));
    EXPECT_EQ(1000., explicitBackground.getBackground());
}

TEST(StainSeparation, bindingIsPerSource)
{
    StainSeparation filter;
    MatScene eightBit(bytes3);
    MatScene twelveBit(words3);
    twelveBit.setChannelSignificantBits({ 12, 12, 12 });
    EXPECT_EQ(255., resolvedBackground(filter, eightBit, bytes3));
    EXPECT_EQ(4095., resolvedBackground(filter, twelveBit, words3));
    EXPECT_EQ(0., filter.getBackground());
    EXPECT_EQ(0., filter.getResolvedBackground());
}

TEST(StainSeparation, settersRejectImmediately)
{
    StainSeparation filter;
    EXPECT_THROW(filter.setBackground(-1.), RuntimeError);
    EXPECT_THROW(filter.setBackground(std::numeric_limits<double>::quiet_NaN()), RuntimeError);
    EXPECT_THROW(filter.setBackground(0.5), RuntimeError);
    EXPECT_THROW(filter.setBackground(0.999), RuntimeError);
    EXPECT_NO_THROW(filter.setBackground(1.));
    EXPECT_NO_THROW(filter.setBackground(0.));
    EXPECT_THROW(filter.setCustomStains({ "A", "B" }, { { 0.1, 0.2, 0.3 } }), RuntimeError);
    EXPECT_THROW(filter.setCustomStains({ "A" }, { { 0.1, 0.2, 0.3 } }), RuntimeError);
    EXPECT_THROW(filter.setCustomStains({ "A", "B", "C", "D" },
        { { 0.1, 0.2, 0.3 }, { 0.3, 0.2, 0.1 }, { 0.2, 0.2, 0.2 }, { 0.5, 0.1, 0.1 } }), RuntimeError);
    // A failed setter leaves the configuration alone.
    EXPECT_EQ(StainPreset::HE, filter.getPreset());
    EXPECT_EQ(0., filter.getBackground());
}

TEST(StainSeparation, rejectsAtBind)
{
    auto bytesScene = [] { return std::make_shared<MatScene>(bytes3); };
    auto he = [] { return withPreset(StainPreset::HE); };

    EXPECT_THROW(wrap(std::make_shared<MatScene>(std::vector<DataType>{ DataType::DT_Byte }), he()), RuntimeError);
    EXPECT_THROW(wrap(std::make_shared<MatScene>(std::vector<DataType>(4, DataType::DT_Byte)), he()), RuntimeError);
    EXPECT_THROW(wrap(std::make_shared<MatScene>(std::vector<DataType>(3, DataType::DT_Float32)), he()),
                 RuntimeError);
    EXPECT_THROW(wrap(std::make_shared<MatScene>(std::vector<DataType>{ DataType::DT_Byte, DataType::DT_Byte,
                                                                         DataType::DT_UInt16 }), he()),
                 RuntimeError);

    const double nan = std::numeric_limits<double>::quiet_NaN();
    const Vector3 good{ 0.1, 0.9, 0.3 };
    EXPECT_THROW(wrap(bytesScene(), withCustom({ "A", "B" }, { { 0., 0., 0. }, good })), RuntimeError);
    EXPECT_THROW(wrap(bytesScene(), withCustom({ "A", "B" }, { { -0.1, 0.9, 0.3 }, { 0.7, 0.2, 0.6 } })),
                 RuntimeError);
    EXPECT_THROW(wrap(bytesScene(), withCustom({ "A", "B" }, { { nan, 0.9, 0.3 }, { 0.7, 0.2, 0.6 } })),
                 RuntimeError);
    EXPECT_THROW(wrap(bytesScene(), withCustom({ "", "B" }, { good, { 0.7, 0.2, 0.6 } })), RuntimeError);
    EXPECT_THROW(wrap(bytesScene(), withCustom({ "A", "B" }, { { 0.3, 0.6, 0.2 }, { 0.6, 1.2, 0.4 } })),
                 RuntimeError);
    EXPECT_THROW(wrap(bytesScene(), withPreset(StainPreset::HED, true)), RuntimeError);
    EXPECT_THROW(wrap(bytesScene(), withCustom({ "A", "B", "C" },
        { { 0.65, 0.70, 0.29 }, { 0.07, 0.99, 0.11 }, { 0.27, 0.57, 0.78 } }, true)), RuntimeError);
    // Custom selected without ever supplying stains.
    EXPECT_THROW(wrap(bytesScene(), withPreset(StainPreset::Custom)), RuntimeError);
}

TEST(StainSeparation, colorProfileIsEmpty)
{
    StainSeparation filter;
    EXPECT_TRUE(filter.computeColorProfile(IccTransform::createSRGBProfile()).isEmpty());
    auto bound = filter.bindToSource(MatScene(bytes3), bytes3, IccTransform::createSRGBProfile());
    ASSERT_NE(nullptr, bound.get());
    EXPECT_TRUE(bound->computeColorProfile(IccTransform::createSRGBProfile()).isEmpty());
    // Provenance is left alone.
    const ColorProfile srgb = IccTransform::createSRGBProfile();
    EXPECT_EQ(srgb.getData(), bound->amendColorProfile(srgb).getData());
}

namespace
{
    std::shared_ptr<Scene> openCmuScene(const std::string& path)
    {
        std::shared_ptr<Slide> slide = openSlide(path, "AUTO");
        return slide->getScene(0);
    }
}

TEST(StainSeparationScene, namesAndTypesThroughPublicApi)
{
    const std::string path = TestTools::getTestImagePath("svs", "CMU-1-Small-Region.svs");
    SLIDEIO_SKIP_IF_IMAGE_MISSING(path);
    std::shared_ptr<Scene> origin = openCmuScene(path);
    ASSERT_NE(nullptr, origin.get());
    StainSeparationWrap wrap;
    wrap.setPreset(StainPreset::HE);
    std::shared_ptr<Scene> scene = transformScene(origin, wrap);
    ASSERT_EQ(2, scene->getNumChannels());
    EXPECT_EQ("Hematoxylin", scene->getChannelName(0));
    EXPECT_EQ("Eosin", scene->getChannelName(1));
    EXPECT_EQ(DataType::DT_Float32, scene->getChannelDataType(0));
    EXPECT_EQ(DataType::DT_Float32, scene->getChannelDataType(1));
}

TEST(StainSeparationScene, readsSingleStainChannel)
{
    const std::string path = TestTools::getTestImagePath("svs", "CMU-1-Small-Region.svs");
    SLIDEIO_SKIP_IF_IMAGE_MISSING(path);
    std::shared_ptr<Scene> origin = openCmuScene(path);
    ASSERT_NE(nullptr, origin.get());
    StainSeparationWrap wrap;
    wrap.setPreset(StainPreset::HE);
    wrap.setResidual(true);
    std::shared_ptr<Scene> scene = transformScene(origin, wrap);
    ASSERT_EQ(3, scene->getNumChannels());

    const std::tuple<int, int, int, int> block{ 0, 0, 256, 256 };
    const size_t pixels = 256 * 256;
    std::vector<float> all(pixels * 3);
    scene->readBlock(block, all.data(), all.size() * sizeof(float));
    for (int channel : { 0, 1 }) {
        std::vector<float> single(pixels);
        scene->readBlockChannels(block, { channel }, single.data(), single.size() * sizeof(float));
        for (size_t i = 0; i < pixels; ++i) {
            ASSERT_EQ(all[i * 3 + channel], single[i]) << "channel " << channel << " pixel " << i;
        }
    }
}

TEST(StainSeparationScene, levelReadMatchesSeparatedLevel)
{
    // A pyramid over the TestScene fake, which renders every pixel from its
    // scene coordinate, so each level has distinct, checkable values.
    auto origin = std::make_shared<TestScene>();
    origin->setRect(cv::Rect(0, 0, 400, 300));
    origin->setNumChannels(3);
    origin->setChannelDataType(DataType::DT_Byte);
    origin->setRenderCoordinates(true);
    origin->addLevel(LevelInfo(0, { 400, 300 }, 1.0, 20.0, { 256, 256 }));
    origin->addLevel(LevelInfo(1, { 200, 150 }, 0.5, 10.0, { 256, 256 }));
    auto originScene = slideio::SceneInternal::createScene(origin);

    StainSeparationWrap wrap;
    wrap.setPreset(StainPreset::HE);
    std::shared_ptr<Scene> scene = transformScene(originScene, wrap);
    std::shared_ptr<CVScene> cvScene = slideio::SceneInternal::getCVScene(scene);

    const int level = 1;
    const cv::Size size(200, 150);
    const cv::Rect rect(0, 0, size.width, size.height);

    cv::Mat originRaster;
    origin->readResampledLevelBlockChannels(level, rect, size, {}, originRaster);
    cv::Mat transformedRaster;
    cvScene->readResampledLevelBlockChannels(level, rect, size, {}, transformedRaster);

    StainSeparation filter;
    filter.setPreset(StainPreset::HE);
    auto bound = filter.bindToSource(*origin, { DataType::DT_Byte, DataType::DT_Byte, DataType::DT_Byte },
                                     origin->getColorProfile());
    ASSERT_NE(nullptr, bound.get());
    cv::Mat expected;
    bound->applyTransformation(originRaster, expected);

    ASSERT_EQ(expected.size(), transformedRaster.size());
    ASSERT_EQ(2, transformedRaster.channels());
    ASSERT_EQ(CV_32F, transformedRaster.depth());
    for (int y = 0; y < expected.rows; ++y) {
        const float* e = expected.ptr<float>(y);
        const float* t = transformedRaster.ptr<float>(y);
        for (int i = 0; i < expected.cols * 2; ++i) {
            ASSERT_NEAR(e[i], t[i], 1e-5) << "y " << y << " i " << i;
        }
    }
}

TEST(StainSeparationScene, colorManagedInputWorks)
{
    const std::string path = TestTools::getTestImagePath("svs", "CMU-1-Small-Region.svs");
    SLIDEIO_SKIP_IF_IMAGE_MISSING(path);
    std::shared_ptr<Scene> origin = openCmuScene(path);
    ASSERT_NE(nullptr, origin.get());
    auto separation = std::make_shared<StainSeparation>();
    separation->setPreset(StainPreset::HE);
    std::list<std::shared_ptr<Transformation>> chain{
        std::make_shared<ColorManagement>(ColorTarget::sRGB), separation };
    std::shared_ptr<Scene> scene = transformSceneEx(origin, chain);
    ASSERT_EQ(2, scene->getNumChannels());
    std::vector<float> buffer(64 * 64 * 2);
    scene->readBlock({ 0, 0, 64, 64 }, buffer.data(), buffer.size() * sizeof(float));
    EXPECT_TRUE(std::all_of(buffer.begin(), buffer.end(), [](float v) { return std::isfinite(v); }));
}

TEST(StainSeparationScene, colorManagementAfterIsRejected)
{
    const std::string path = TestTools::getTestImagePath("svs", "CMU-1-Small-Region.svs");
    SLIDEIO_SKIP_IF_IMAGE_MISSING(path);
    std::shared_ptr<Scene> origin = openCmuScene(path);
    ASSERT_NE(nullptr, origin.get());
    std::list<std::shared_ptr<Transformation>> chain{
        std::make_shared<StainSeparation>(), std::make_shared<ColorManagement>(ColorTarget::sRGB) };
    EXPECT_THROW(transformSceneEx(origin, chain), RuntimeError);
}

TEST(StainSeparationScene, copyKeepsConfiguration)
{
    StainSeparation original;
    original.setPreset(StainPreset::HDAB);
    original.setResidual(true);
    original.setBackground(240.);
    auto copy = std::dynamic_pointer_cast<StainSeparation>(makeTransformationCopy(original));
    ASSERT_NE(nullptr, copy.get());
    EXPECT_EQ(StainPreset::HDAB, copy->getPreset());
    EXPECT_TRUE(copy->getResidual());
    EXPECT_EQ(240., copy->getBackground());

    StainSeparationWrap wrap;
    wrap.setPreset(StainPreset::HDAB);
    wrap.setResidual(true);
    wrap.setBackground(240.);
    auto wrapCopy = std::dynamic_pointer_cast<StainSeparationWrap>(makeTransformationCopy(wrap));
    ASSERT_NE(nullptr, wrapCopy.get());
    EXPECT_EQ(StainPreset::HDAB, wrapCopy->getPreset());
    EXPECT_TRUE(wrapCopy->getResidual());
    EXPECT_EQ(240., wrapCopy->getBackground());
}

TEST(StainSeparationScene, sceneIsIndependentOfLaterWrapperChanges)
{
    // The converter re-creates a transformed scene once per reader thread
    // (rewrapOrigin). Each re-creation must bind the configuration the scene
    // was made with, not whatever the caller's wrapper says by then.
    auto origin = std::make_shared<TestScene>();
    origin->setRect(cv::Rect(0, 0, 64, 64));
    origin->setNumChannels(3);
    origin->setChannelDataType(DataType::DT_Byte);
    auto originScene = slideio::SceneInternal::createScene(origin);

    StainSeparationWrap wrap;
    wrap.setPreset(StainPreset::HE);
    std::shared_ptr<Scene> scene = transformScene(originScene, wrap);
    ASSERT_EQ(2, scene->getNumChannels());

    wrap.setResidual(true);
    EXPECT_EQ(2, scene->getNumChannels());
    std::shared_ptr<CVScene> rewrapped = slideio::SceneInternal::getCVScene(scene)->rewrapOrigin(origin);
    EXPECT_EQ(2, rewrapped->getNumChannels());

    // The same through the transformation list, whose shared_ptrs the caller keeps.
    auto filter = std::make_shared<StainSeparation>();
    std::list<std::shared_ptr<Transformation>> chain{ filter };
    std::shared_ptr<Scene> listScene = transformSceneEx(originScene, chain);
    filter->setResidual(true);
    EXPECT_EQ(2, slideio::SceneInternal::getCVScene(listScene)->rewrapOrigin(origin)->getNumChannels());
}

TEST(StainSeparationScene, wrapperCopyOwnsItsFilter)
{
    StainSeparationWrap original;
    original.setPreset(StainPreset::HE);
    StainSeparationWrap copy(original);
    StainSeparationWrap assigned;
    assigned = original;
    original.setResidual(true);
    original.setPreset(StainPreset::HDAB);
    EXPECT_FALSE(copy.getResidual());
    EXPECT_EQ(StainPreset::HE, copy.getPreset());
    EXPECT_FALSE(assigned.getResidual());
    EXPECT_EQ(StainPreset::HE, assigned.getPreset());
    EXPECT_NE(original.getFilter().get(), copy.getFilter().get());
}

TEST(StainSeparationScene, presetSwitchKeepsCustomStains)
{
    const std::vector<std::string> names{ "Alpha", "Beta" };
    const std::vector<Vector3> vectors{ { 0.65, 0.70, 0.29 }, { 0.07, 0.99, 0.11 } };
    StainSeparationWrap wrap;
    wrap.setCustomStains(names, vectors);
    EXPECT_EQ(StainPreset::Custom, wrap.getPreset());

    wrap.setPreset(StainPreset::HE);
    ASSERT_EQ(2u, wrap.getStainNames().size());
    EXPECT_EQ("Hematoxylin", wrap.getStainNames()[0]);
    EXPECT_EQ("Eosin", wrap.getStainNames()[1]);

    wrap.setPreset(StainPreset::Custom);
    EXPECT_EQ(names, wrap.getStainNames());
    EXPECT_EQ(vectors, wrap.getStainVectors());
}
