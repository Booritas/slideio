// This file is part of slideio project.
// It is subject to the license terms in the LICENSE file found in the top-level directory
// of this distribution and at http://slideio.com/license.html.
#include <gtest/gtest.h>
#include <list>
#include <memory>
#include "tests/testlib/testscene.hpp"
#include "slideio/core/exceptions.hpp"
#include "slideio/transformer/cannyfilter.hpp"
#include "slideio/transformer/colortransformation.hpp"
#include "slideio/transformer/gaussianblurfilter.hpp"
#include "slideio/transformer/transformationex.hpp"
#include "slideio/transformer/transformerscene.hpp"

using namespace slideio;

namespace
{
    // TestScene reports no channel names of its own; this one reports distinct ones.
    class NamedScene : public TestScene
    {
    public:
        std::string getChannelName(int channel) const override {
            return "origin" + std::to_string(channel);
        }
    };

    std::shared_ptr<NamedScene> namedOrigin()
    {
        auto origin = std::make_shared<NamedScene>();
        origin->setNumChannels(3);
        origin->setChannelDataType(DataType::DT_Byte);
        return origin;
    }

    // Replaces the channels with two float ones called A and B.
    class RenamingTransformation : public TransformationEx
    {
    public:
        std::vector<DataType> computeChannelDataTypes(const std::vector<DataType>&) const override {
            return { DataType::DT_Float32, DataType::DT_Float32 };
        }
        std::vector<std::string> computeChannelNames(const std::vector<std::string>&) const override {
            return { "A", "B" };
        }
        void applyTransformation(const cv::Mat& block, cv::OutputArray transformedBlock) const override {
            block.copyTo(transformedBlock);
        }
    };

    // Declares two channels but names some other number of them: a broken
    // override the scene must refuse.
    class MisnamingTransformation : public RenamingTransformation
    {
    public:
        explicit MisnamingTransformation(std::vector<std::string> names) : m_names(std::move(names)) {}
        std::vector<std::string> computeChannelNames(const std::vector<std::string>&) const override {
            return m_names;
        }
    private:
        std::vector<std::string> m_names;
    };

    std::shared_ptr<TransformerScene> wrap(const std::shared_ptr<CVScene>& origin,
                                           std::initializer_list<std::shared_ptr<Transformation>> chain)
    {
        return std::make_shared<TransformerScene>(origin, std::list<std::shared_ptr<Transformation>>(chain));
    }
}

TEST(ChannelNames, passThroughKeepsOriginNames)
{
    auto scene = wrap(namedOrigin(), { std::make_shared<GaussianBlurFilter>() });
    ASSERT_EQ(scene->getNumChannels(), 3);
    EXPECT_EQ(scene->getChannelName(0), "origin0");
    EXPECT_EQ(scene->getChannelName(1), "origin1");
    EXPECT_EQ(scene->getChannelName(2), "origin2");
}

TEST(ChannelNames, grayKeepsOriginChannelZeroName)
{
    auto gray = std::make_shared<ColorTransformation>();
    gray->setColorSpace(ColorSpace::GRAY);
    auto scene = wrap(namedOrigin(), { gray });
    ASSERT_EQ(scene->getNumChannels(), 1);
    EXPECT_EQ(scene->getChannelName(0), "origin0");
}

TEST(ChannelNames, cannyKeepsOriginChannelZeroName)
{
    auto scene = wrap(namedOrigin(), { std::make_shared<CannyFilter>() });
    ASSERT_EQ(scene->getNumChannels(), 1);
    EXPECT_EQ(scene->getChannelName(0), "origin0");
}

TEST(ChannelNames, overridingTransformationRenames)
{
    auto scene = wrap(namedOrigin(), { std::make_shared<RenamingTransformation>() });
    ASSERT_EQ(scene->getNumChannels(), 2);
    EXPECT_EQ(scene->getChannelName(0), "A");
    EXPECT_EQ(scene->getChannelName(1), "B");
}

TEST(ChannelNames, chainAccumulates)
{
    auto scene = wrap(namedOrigin(), { std::make_shared<RenamingTransformation>(),
                                       std::make_shared<GaussianBlurFilter>() });
    ASSERT_EQ(scene->getNumChannels(), 2);
    EXPECT_EQ(scene->getChannelName(0), "A");
    EXPECT_EQ(scene->getChannelName(1), "B");
}

TEST(ChannelNames, nameAndTypeCountsMustAgree)
{
    const std::vector<std::string> tooFew{ "A" };
    const std::vector<std::string> tooMany{ "A", "B", "C" };
    EXPECT_THROW(wrap(namedOrigin(), { std::make_shared<MisnamingTransformation>(tooFew) }), RuntimeError);
    EXPECT_THROW(wrap(namedOrigin(), { std::make_shared<MisnamingTransformation>(tooMany) }), RuntimeError);
}

TEST(ChannelNames, outOfRangeIndexReturnsEmpty)
{
    auto scene = wrap(namedOrigin(), { std::make_shared<RenamingTransformation>() });
    ASSERT_EQ(scene->getNumChannels(), 2);
    EXPECT_EQ(scene->getChannelName(-1), "");
    EXPECT_EQ(scene->getChannelName(2), "");
}
