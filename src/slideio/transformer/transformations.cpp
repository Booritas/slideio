// This file is part of slideio project.
// It is subject to the license terms in the LICENSE file found in the top-level directory
// of this distribution and at http://slideio.com/license.html.
#include "transformations.hpp"
#include "slideio/core/exceptions.hpp"
#include "slideio/transformer/checkedcast.hpp"
#include "slideio/transformer/colortransformation.hpp"
#include "slideio/transformer/colormanagement.hpp"
#include "slideio/transformer/stainseparation.hpp"
#include "slideio/transformer/gaussianblurfilter.hpp"
#include "slideio/transformer/laplacianfilter.hpp"
#include "slideio/transformer/medianblurfilter.hpp"
#include "slideio/transformer/scharrfilter.hpp"
#include "slideio/transformer/sobelfilter.hpp"
#include "slideio/transformer/cannyfilter.hpp"
#include "slideio/transformer/bilateralfilter.hpp"
#include "slideio/transformer/wrappers.hpp"

using namespace slideio;

std::shared_ptr<Transformation> slideio::makeTransformationCopy(const Transformation& source)
{
    TransformationType type = source.getType();
    switch (type) {
    case TransformationType::GaussianBlurFilter:
        {
            const GaussianBlurFilter& filter = checkedTransformationCast<GaussianBlurFilter>(source);
            std::shared_ptr<TransformationEx> transformation(new GaussianBlurFilter(filter));
            return transformation;
        }
    case TransformationType::MedianBlurFilter:
        {
            const MedianBlurFilter& filter = checkedTransformationCast<MedianBlurFilter>(source);
            std::shared_ptr<TransformationEx> transformation(new MedianBlurFilter(filter));
            return transformation;
        }
    case TransformationType::SobelFilter:
        {
            const SobelFilter& filter = checkedTransformationCast<SobelFilter>(source);
            std::shared_ptr<TransformationEx> transformation(new SobelFilter(filter));
            return transformation;
        }
    case TransformationType::ScharrFilter:
        {
            const ScharrFilter& filter = checkedTransformationCast<ScharrFilter>(source);
            std::shared_ptr<TransformationEx> transformation(new ScharrFilter(filter));
            return transformation;
        }
    case TransformationType::LaplacianFilter:
        {
            const LaplacianFilter& filter = checkedTransformationCast<LaplacianFilter>(source);
            std::shared_ptr<TransformationEx> transformation(new LaplacianFilter(filter));
            return transformation;
        }
    case TransformationType::BilateralFilter:
        {
            const BilateralFilter& filter = checkedTransformationCast<BilateralFilter>(source);
            std::shared_ptr<TransformationEx> transformation(new BilateralFilter(filter));
            return transformation;
        }
    case TransformationType::CannyFilter:
        {
            const CannyFilter& filter = checkedTransformationCast<CannyFilter>(source);
            std::shared_ptr<TransformationEx> transformation(new CannyFilter(filter));
            return transformation;
        }
    case TransformationType::ColorTransformation:
        {
            const ColorTransformation& filter = checkedTransformationCast<ColorTransformation>(source);
            std::shared_ptr<TransformationEx> transformation(new ColorTransformation(filter));
            return transformation;
        }
    case TransformationType::ColorManagement:
        {
            const ColorManagement& filter = checkedTransformationCast<ColorManagement>(source);
            std::shared_ptr<TransformationEx> transformation(new ColorManagement(filter));
            return transformation;
        }
    case TransformationType::StainSeparation:
        {
            const StainSeparation& filter = checkedTransformationCast<StainSeparation>(source);
            std::shared_ptr<TransformationEx> transformation(new StainSeparation(filter));
            return transformation;
        }
    default:
        RAISE_RUNTIME_ERROR << "Unsupported transformation type " << (int)type << ".";
    }
}

std::shared_ptr<TransformationWrapper> slideio::makeTransformationCopy(const TransformationWrapper& source) {
    TransformationType type = source.getType();
    switch (type) {
    case TransformationType::GaussianBlurFilter:
        {
            const GaussianBlurFilterWrap& filter = checkedTransformationCast<GaussianBlurFilterWrap>(source);
            std::shared_ptr<TransformationWrapper> transformation(new GaussianBlurFilterWrap(filter));
            return transformation;
        }
    case TransformationType::MedianBlurFilter:
        {
            const MedianBlurFilterWrap& filter = checkedTransformationCast<MedianBlurFilterWrap>(source);
            std::shared_ptr<TransformationWrapper> transformation(new MedianBlurFilterWrap(filter));
            return transformation;
        }
    case TransformationType::SobelFilter:
        {
            const SobelFilterWrap& filter = checkedTransformationCast<SobelFilterWrap>(source);
            std::shared_ptr<TransformationWrapper> transformation(new SobelFilterWrap(filter));
            return transformation;
        }
    case TransformationType::ScharrFilter:
        {
            const ScharrFilterWrap& filter = checkedTransformationCast<ScharrFilterWrap>(source);
            std::shared_ptr<TransformationWrapper> transformation(new ScharrFilterWrap(filter));
            return transformation;
        }
    case TransformationType::LaplacianFilter:
        {
            const LaplacianFilterWrap& filter = checkedTransformationCast<LaplacianFilterWrap>(source);
            std::shared_ptr<TransformationWrapper> transformation(new LaplacianFilterWrap(filter));
            return transformation;
        }
    case TransformationType::BilateralFilter:
        {
            const BilateralFilterWrap& filter = checkedTransformationCast<BilateralFilterWrap>(source);
            std::shared_ptr<TransformationWrapper> transformation(new BilateralFilterWrap(filter));
            return transformation;
        }
    case TransformationType::CannyFilter:
        {
            const CannyFilterWrap& filter = checkedTransformationCast<CannyFilterWrap>(source);
            std::shared_ptr<TransformationWrapper> transformation(new CannyFilterWrap(filter));
            return transformation;
        }
    case TransformationType::ColorTransformation:
        {
            const ColorTransformationWrap& filter = checkedTransformationCast<ColorTransformationWrap>(source);
            std::shared_ptr<TransformationWrapper> transformation(new ColorTransformationWrap(filter));
            return transformation;
        }
    case TransformationType::ColorManagement:
        {
            const ColorManagementWrap& filter = checkedTransformationCast<ColorManagementWrap>(source);
            std::shared_ptr<TransformationWrapper> transformation(new ColorManagementWrap(filter));
            return transformation;
        }
    case TransformationType::StainSeparation:
        {
            const StainSeparationWrap& filter = checkedTransformationCast<StainSeparationWrap>(source);
            std::shared_ptr<TransformationWrapper> transformation(new StainSeparationWrap(filter));
            return transformation;
        }
    default:
        RAISE_RUNTIME_ERROR << "Unsupported transformation type " << (int)type << ".";
    }
}
