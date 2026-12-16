//
// Copyright 2022 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#include "pxr/usdImaging/usdImaging/renderSettingsAdapter.h"

#include "pxr/usdImaging/usdImaging/dataSourceRenderPrims.h"
#include "pxr/usdImaging/usdImaging/delegate.h"
#include "pxr/usdImaging/usdImaging/indexProxy.h"
#include "pxr/usdImaging/usdImaging/tokens.h"

#include "pxr/imaging/hd/renderSettings.h"
#include "pxr/imaging/hd/tokens.h"
#include "pxr/imaging/hd/types.h"

#include "pxr/usd/sdf/path.h"
#include "pxr/usd/usd/prim.h"
#include "pxr/usd/usd/relationship.h"
#include "pxr/usd/usd/schemaRegistry.h"
#include "pxr/usd/usdRender/product.h"
#include "pxr/usd/usdRender/settings.h"
#include "pxr/usd/usdRender/spec.h"
#include "pxr/usd/usdRender/tokens.h"
#include "pxr/usd/usdRender/var.h"

#include "pxr/base/arch/stackTrace.h"
#include "pxr/base/tf/diagnostic.h"
#include "pxr/base/vt/value.h"

#include <vector>

PXR_NAMESPACE_OPEN_SCOPE

TF_REGISTRY_FUNCTION(TfType)
{
    typedef UsdImagingRenderSettingsAdapter Adapter;
    TfType t = TfType::Define<Adapter, TfType::Bases<Adapter::BaseAdapter> >();
    t.SetFactory< UsdImagingPrimAdapterFactory<Adapter> >();
}

UsdImagingRenderSettingsAdapter::~UsdImagingRenderSettingsAdapter()
{
}

// -------------------------------------------------------------------------- //
// 2.0 Prim adapter API
// -------------------------------------------------------------------------- //

TfTokenVector
UsdImagingRenderSettingsAdapter::GetImagingSubprims(UsdPrim const& prim)
{
    return { TfToken() };
}

TfToken
UsdImagingRenderSettingsAdapter::GetImagingSubprimType(
    UsdPrim const& prim,
    TfToken const& subprim)
{
    if (subprim.IsEmpty()) {
        return HdPrimTypeTokens->renderSettings;
    }
    return TfToken();
}

HdContainerDataSourceHandle
UsdImagingRenderSettingsAdapter::GetImagingSubprimData(
    UsdPrim const& prim,
    TfToken const& subprim,
    const UsdImagingDataSourceStageGlobals &stageGlobals)
{
    if (subprim.IsEmpty()) {
        return UsdImagingDataSourceRenderSettingsPrim::New(
                    prim.GetPath(), prim, stageGlobals);
    }

    return nullptr;
}

HdDataSourceLocatorSet
UsdImagingRenderSettingsAdapter::InvalidateImagingSubprim(
    UsdPrim const& prim,
    TfToken const& subprim,
    TfTokenVector const& properties,
    const UsdImagingPropertyInvalidationType invalidationType)
{
    if (subprim.IsEmpty()) {
        return UsdImagingDataSourceRenderSettingsPrim::Invalidate(
            prim, subprim, properties, invalidationType);
    }

    return HdDataSourceLocatorSet();
}

// -------------------------------------------------------------------------- //
// 1.0 Prim adapter API
// -------------------------------------------------------------------------- //

bool
UsdImagingRenderSettingsAdapter::IsSupported(
    UsdImagingIndexProxy const* index) const
{
    return index->IsBprimTypeSupported(HdPrimTypeTokens->renderSettings);
}

SdfPath
UsdImagingRenderSettingsAdapter::Populate(
    UsdPrim const& prim,
    UsdImagingIndexProxy* index,
    UsdImagingInstancerContext const* instancerContext)
{
    SdfPath const rsPrimPath = prim.GetPath();
    index->InsertBprim(HdPrimTypeTokens->renderSettings, rsPrimPath, prim);
    HD_PERF_COUNTER_INCR(UsdImagingTokens->usdPopulatedPrimCount);

    // For all relationships on the render settings prim, if those relationships
    // target prims that would not otherwise be populated (either because they
    // have no functional Hydra 1 adapter or because they are excluded from
    // population by ShouldCullSubtree()), we create dependencies on those prims
    // so changes to them get forwarded to the render settings prim. For those
    // that do have functional adapters but are not otherwise populated, we
    // also populate them.
    const std::vector<UsdRelationship>& rels = prim.GetAuthoredRelationships();
    SdfPathSet visited;
    for (const UsdRelationship& rel : rels) {
        SdfPathVector targets;
        rel.GetForwardedTargets(&targets);
        for (const SdfPath& target : targets) {
            const SdfPath& targetPrimPath = target.GetPrimPath();
            if (visited.count(targetPrimPath) > 0) { continue; }
            visited.insert(targetPrimPath);
            const UsdPrim& targetPrim = prim.GetStage()->GetPrimAtPath(
                targetPrimPath);
            if (!targetPrim) { continue; }
            // Find render products and (transitively) render var prims targeted
            // by this prim and add dependencies on them to the render settings
            // prim.
            if (const auto& product = UsdRenderProduct(targetPrim)) {
                index->AddDependency(/* to   */ rsPrimPath,
                                     /* from */ targetPrim);
                SdfPathVector vars;
                product.GetOrderedVarsRel().GetForwardedTargets(&vars);
                for (const SdfPath& var : vars) {
                    const SdfPath& varPrimPath = var.GetPrimPath();
                    if (visited.count(varPrimPath) > 0) { continue; }
                    visited.insert(varPrimPath);
                    const UsdPrim& varPrim = prim.GetStage()
                        ->GetPrimAtPath(varPrimPath);
                    if (varPrim && varPrim.IsA<UsdRenderVar>()) {
                        index->AddDependency(/* to   */ rsPrimPath,
                                             /* from */ varPrim);
                    }
                }
                // Render products and vars are never populated to Hydra 1.
                continue;
            }
            // Avoid adding dependencies on or populating prims that would
            // otherwise get populated in the ordinary course of things.
            // Ordinary population skips prims for which ShouldCullSubtree() is
            // true, so we will skip prims for which it returns false.
            if (!ShouldCullSubtree(targetPrim)) { continue; }
            index->AddDependency(/* to   */ rsPrimPath,
                                 /* from */ targetPrim);
            UsdImagingPrimAdapterSharedPtr adapter =
                _GetPrimAdapter(targetPrim);
            if (!adapter) { continue; }
            adapter->Populate(targetPrim, index, nullptr);
        }
    }

    return prim.GetPath();
}

void
UsdImagingRenderSettingsAdapter::_RemovePrim(
    SdfPath const& cachePath,
    UsdImagingIndexProxy* index)
{
    index->RemoveBprim(HdPrimTypeTokens->renderSettings, cachePath);
}

void
UsdImagingRenderSettingsAdapter::TrackVariability(
    UsdPrim const& prim,
    SdfPath const& cachePath,
    HdDirtyBits* timeVaryingBits,
    UsdImagingInstancerContext const* instancerContext) const
{
    // If any of the RenderSettings attributes are time varying
    // we will assume all RenderSetting params are time-varying.
    const std::vector<UsdAttribute> &attrs = prim.GetAttributes();
    TF_FOR_ALL(attrIter, attrs) {
        const UsdAttribute& attr = *attrIter;
        if (attr.ValueMightBeTimeVarying()) {
            *timeVaryingBits |= HdChangeTracker::DirtyParams;
        }
    }
}

// Thread safe.
//  * Populate dirty bits for the given \p time.
void
UsdImagingRenderSettingsAdapter::UpdateForTime(
    UsdPrim const& prim,
    SdfPath const& cachePath,
    UsdTimeCode time,
    HdDirtyBits requestedBits,
    UsdImagingInstancerContext const* instancerContext) const
{
}

HdDirtyBits
UsdImagingRenderSettingsAdapter::ProcessPropertyChange(
    UsdPrim const& prim,
    SdfPath const& cachePath,
    TfToken const& propertyName)
{
    if (propertyName == UsdRenderTokens->includedPurposes) {
        return HdRenderSettings::DirtyIncludedPurposes;
    }
    if (propertyName == UsdRenderTokens->materialBindingPurposes) {
        return HdRenderSettings::DirtyMaterialBindingPurposes;
    }
    if (propertyName == UsdRenderTokens->renderingColorSpace) {
        return HdRenderSettings::DirtyRenderingColorSpace;
    }
    // XXX Bucket all other changes as product or namespaced setting related.
    HdDirtyBits bits =
        HdRenderSettings::DirtyNamespacedSettings |
        HdRenderSettings::DirtyRenderProducts;

    // XXX: But also include the finer bit if appropriate.
    if (propertyName == UsdRenderTokens->disableMotionBlur) {
        bits |= HdRenderSettings::DirtyDisableMotionBlur;
    } else if (propertyName == UsdRenderTokens->disableDepthOfField) {
        bits |= HdRenderSettings::DirtyDisableDepthOfField;
    } else if (propertyName == UsdRenderTokens->camera) {
        bits |= HdRenderSettings::DirtyCamera;
    }
    return bits;
}

void
UsdImagingRenderSettingsAdapter::MarkDirty(
    UsdPrim const& prim,
    SdfPath const& cachePath,
    HdDirtyBits dirty,
    UsdImagingIndexProxy* index)
{
    index->MarkBprimDirty(cachePath, dirty);
}

namespace {

static HdRenderSettings::RenderProducts
_ToHdRenderProducts(UsdRenderSpec const &renderSpec)
{
    HdRenderSettings::RenderProducts hdProducts;
    hdProducts.reserve(renderSpec.products.size());

    for (auto const &product : renderSpec.products) {
        HdRenderSettings::RenderProduct hdProduct;
        hdProduct.productPath = product.renderProductPath;
        hdProduct.type = product.type;
        hdProduct.name = product.name;
        hdProduct.resolution = product.resolution;

        hdProduct.renderVars.reserve(product.renderVarIndices.size());
        for (size_t const &varId : product.renderVarIndices) {
            UsdRenderSpec::RenderVar const &rv =
                renderSpec.renderVars[varId];
            HdRenderSettings::RenderProduct::RenderVar hdVar;
            hdVar.varPath = rv.renderVarPath;
            hdVar.dataType = rv.dataType;
            hdVar.sourceName = rv.sourceName;
            hdVar.sourceType = rv.sourceType;
            hdVar.namespacedSettings = rv.namespacedSettings;

            hdProduct.renderVars.push_back(std::move(hdVar));
        }

        hdProduct.cameraPath = product.cameraPath;
        hdProduct.pixelAspectRatio = product.pixelAspectRatio;
        hdProduct.aspectRatioConformPolicy =
            product.aspectRatioConformPolicy;
        hdProduct.apertureSize = product.apertureSize;
        hdProduct.dataWindowNDC = product.dataWindowNDC;

        hdProduct.disableMotionBlur = product.disableMotionBlur;
        hdProduct.disableDepthOfField = product.disableDepthOfField;
        hdProduct.namespacedSettings = product.namespacedSettings;

        hdProducts.push_back(std::move(hdProduct));
    }

    return hdProducts;
}

}

VtValue
UsdImagingRenderSettingsAdapter::Get(
    UsdPrim const& prim,
    SdfPath const& cachePath,
    TfToken const& key,
    UsdTimeCode time,
    VtIntArray *outIndices) const
{
    // Gather authored settings attributes on the render settings prim.
    if (key == HdRenderSettingsPrimTokens->namespacedSettings) {
        VtDictionary settings = UsdRenderComputeNamespacedSettings(
            prim, _GetRenderSettingsNamespaces());
        return VtValue(settings);
    }

    if (key == HdRenderSettingsPrimTokens->renderProducts) {
        UsdRenderSpec renderSpec = UsdRenderComputeSpec(
            UsdRenderSettings(prim), _GetRenderSettingsNamespaces());

        return VtValue(_ToHdRenderProducts(renderSpec));
    }

    if (key == HdRenderSettingsPrimTokens->includedPurposes) {
        VtArray<TfToken> purposes;
        UsdRenderSettings(prim).GetIncludedPurposesAttr().Get(&purposes);
        return VtValue(purposes);
    }

    if (key == HdRenderSettingsPrimTokens->materialBindingPurposes) {
        VtArray<TfToken> purposes;
        UsdRenderSettings(prim).GetMaterialBindingPurposesAttr().Get(&purposes);
        return VtValue(purposes);
    }

    if (key == HdRenderSettingsPrimTokens->renderingColorSpace) {
        TfToken colorSpace;
        UsdRenderSettings(prim).GetRenderingColorSpaceAttr().Get(&colorSpace);
        return VtValue(colorSpace);
    }

    if (key == HdRenderSettingsPrimTokens->camera) {
        SdfPathVector camPaths;
        UsdRenderSettings(prim).GetCameraRel().GetForwardedTargets(&camPaths);
        if (camPaths.empty() || camPaths.front().IsEmpty()) {
            return VtValue(); // avoid VtValue holding empty SdfPath
        }
        return VtValue(camPaths.front());
    }

    if (key == HdRenderSettingsPrimTokens->disableDepthOfField) {
        bool disableDepthOfField = false;
        UsdRenderSettings(prim).GetDisableDepthOfFieldAttr()
            .Get(&disableDepthOfField);
        return VtValue(disableDepthOfField);
    }

    if (key == HdRenderSettingsPrimTokens->disableMotionBlur) {
        bool disableMotionBlur = false;
        UsdRenderSettings(prim).GetDisableMotionBlurAttr()
            .Get(&disableMotionBlur);
        return VtValue(disableMotionBlur);
    }

    TF_CODING_ERROR(
        "Property %s not supported for RenderSettings by UsdImaging, path: %s",
        key.GetText(), cachePath.GetText());
    return VtValue();
}

PXR_NAMESPACE_CLOSE_SCOPE
