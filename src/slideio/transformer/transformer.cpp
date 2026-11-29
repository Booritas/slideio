// This file is part of slideio project.
// It is subject to the license terms in the LICENSE file found in the top-level directory
// of this distribution and at http://slideio.com/license.html.
#include "slideio/transformer/transformer.hpp"
#include "slideio/slideio/sceneinternal.hpp"
#include "slideio/transformer/transformations.hpp"
#include "slideio/transformer/transformerscene.hpp"
#include "slideio/core/exceptions.hpp"
#include "slideio/transformer/checkedcast.hpp"
#include "slideio/slideio/scene.hpp"
#include "slideio/transformer/transformationtype.hpp"
#include "slideio/transformer/wrappers.hpp"
#include "slideio/transformer/filters.hpp"
#include "slideio/transformer/stainseparation.hpp"

using namespace slideio;

std::shared_ptr<Scene> slideio::transformScene(std::shared_ptr<slideio::Scene> scene, Transformation& transform)
{
    auto ptr = makeTransformationCopy(transform);
    std::list<std::shared_ptr<Transformation>> transforms;
    transforms.push_back(ptr);
    std::shared_ptr<CVScene> transformedCVScene(new TransformerScene(slideio::SceneInternal::getCVScene(scene), transforms));
    std::shared_ptr<Scene> transformerScene = slideio::SceneInternal::createScene(transformedCVScene);
    return transformerScene;
}

std::shared_ptr<Scene> slideio::transformSceneEx(std::shared_ptr<Scene> scene, std::list<std::shared_ptr<Transformation>>& transforms)
{
    // The scene keeps a copy of every transformation of its own. It re-binds
    // them each time it is re-created over a new origin (rewrapOrigin, once per
    // converter reader thread), so a caller -- or a wrapper sharing the object --
    // changing one afterwards must not reach the scene: for StainSeparation
    // that would change the channel count under it.
    std::list<std::shared_ptr<Transformation>> owned;
    for (const auto& transform : transforms) {
        if (!transform) {
            RAISE_RUNTIME_ERROR << "transformSceneEx: null transformation in the chain";
        }
        owned.push_back(makeTransformationCopy(*transform));
    }
    std::shared_ptr<CVScene> transformedCVScene(new TransformerScene(slideio::SceneInternal::getCVScene(scene), owned));
    std::shared_ptr<slideio::Scene> transformerScene = slideio::SceneInternal::createScene(transformedCVScene);
    return transformerScene;
}


static std::shared_ptr<Transformation> transformFromWrapper(std::shared_ptr<slideio::Scene> scene, TransformationWrapper* wrap) {
    switch (wrap->getType())
    {
    case TransformationType::ScharrFilter:
        return checkedTransformationCast<ScharrFilterWrap>(*wrap).getFilter();
    case TransformationType::SobelFilter:
        return checkedTransformationCast<SobelFilterWrap>(*wrap).getFilter();
    case TransformationType::GaussianBlurFilter:
        return checkedTransformationCast<GaussianBlurFilterWrap>(*wrap).getFilter();
    case TransformationType::MedianBlurFilter:
        return checkedTransformationCast<MedianBlurFilterWrap>(*wrap).getFilter();
    case TransformationType::BilateralFilter:
        return checkedTransformationCast<BilateralFilterWrap>(*wrap).getFilter();
    case TransformationType::CannyFilter:
        return checkedTransformationCast<CannyFilterWrap>(*wrap).getFilter();
    case TransformationType::LaplacianFilter:
        return checkedTransformationCast<LaplacianFilterWrap>(*wrap).getFilter();
    case TransformationType::ColorTransformation:
        return checkedTransformationCast<ColorTransformationWrap>(*wrap).getFilter();
    case TransformationType::ColorManagement:
        return checkedTransformationCast<ColorManagementWrap>(*wrap).getFilter();
    case TransformationType::StainSeparation:
        return checkedTransformationCast<StainSeparationWrap>(*wrap).getFilter();
    default:
        RAISE_RUNTIME_ERROR << "Unknown transformation type: " << wrap->getType();
    }
}

std::shared_ptr<Scene> slideio::transformScene(std::shared_ptr<Scene> scene, TransformationWrapper& wrapper)
{
    std::shared_ptr<Transformation> transform = transformFromWrapper(scene, &wrapper);
    std::list<std::shared_ptr<Transformation>> transforms;
    transforms.push_back(transform);
    return transformSceneEx(scene, transforms);
}

std::shared_ptr<Scene> slideio::transformSceneEx(std::shared_ptr<Scene> scene, std::list<std::shared_ptr<TransformationWrapper>>& wrappers)
{
    std::list<std::shared_ptr<Transformation>> transforms;
    for (auto& wrap : wrappers)
    {
        std::shared_ptr<Transformation> transform = transformFromWrapper(scene, wrap.get());
        transforms.push_back(transform);
    }
    return transformSceneEx(scene, transforms);
}