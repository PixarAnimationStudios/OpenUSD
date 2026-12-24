//
// Copyright 2023 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//

#ifndef PXR_IMAGING_HD_UTILS_H
#define PXR_IMAGING_HD_UTILS_H

#include "pxr/pxr.h"
#include "pxr/imaging/hd/api.h"
#include "pxr/imaging/hd/dataSource.h"
#include "pxr/imaging/hd/material.h"
#include "pxr/imaging/cameraUtil/conformWindow.h"

#include "pxr/base/tf/declarePtrs.h"
#include "pxr/usd/sdf/path.h"

#include <iosfwd>
#include <memory>
#include <string>
#include <unordered_map>

PXR_NAMESPACE_OPEN_SCOPE

TF_DECLARE_REF_PTRS(HdSceneIndexBase);

class TfToken;

/// A namespace for general purpose utilities useful with Hydra.
namespace HdUtils {

/// \class RenderInstanceTracker
///
/// A simple facility to associate an application object managed by
/// `std::shared_ptr` with a render instance id.
///
/// This is useful with the scene index callback registration facility
/// in HdSceneIndexPluginRegistry.
/// The callback is registered once, but may be invoked each time the
/// scene index graph is created (this currently happens during the render index
/// construction).
/// Futhermore, an application may spawn several render index instances and thus
/// the (same) callback may be invoked several times, necessitating a way to
/// map the callback back to the associated scene index instance.
///
/// The RenderInstanceTracker facility provides a way to register,
/// unregister and query an object that is tied to a render instance id,
/// which is provided as a callback argument.
///
/// `RegisterInstance` should be invoked before the scene index callback is
/// invoked (i.e., prior to render index construction).
///
/// `UnregisterInstance` is typically invoked prior to render index destruction.
/// 
/// \note This facility isn't thread-safe.
///
/// \sa HdSceneIndexPluginRegistry::SceneIndexAppendCallback
/// \sa HdSceneIndexPluginRegistry::RegisterSceneIndexForRenderer
///
template <typename T>
class RenderInstanceTracker
{
public:
    using TWeakPtr = std::weak_ptr<T>;
    using TSharedPtr = std::shared_ptr<T>;

    /// Register the given instance and renderInstanceId
    void RegisterInstance(
        std::string const &renderInstanceId,
        TSharedPtr const &sp)
    {
        if (!sp) {
            return;
        }

        auto res = idInstanceMap.insert({renderInstanceId, sp});
        if (!res.second) { // wasn't inserted
            TWeakPtr &wp = res.first->second;
            if (auto handle = wp.lock()) {
                // Found entry with valid handle. This can happen if the
                // renderInstanceId isn't unique enough. Leave the existing
                // entry as-is.
                TF_WARN(
                    "An instance with renderInstanceId %s was already "
                    "registered previously.", renderInstanceId.c_str());
                return;
            }
            res.first->second = sp;
        }
    }

    /// Unregister the given renderInstanceId.
    void UnregisterInstance(
        std::string const &renderInstanceId)
    {
        idInstanceMap.erase(renderInstanceId);
    }

    /// Get the instance associated with the renderInstanceId.
    TSharedPtr GetInstance(std::string const &renderInstanceId)
    {
        const auto it = idInstanceMap.find(renderInstanceId);
        if (it != idInstanceMap.end()) {
            if (TSharedPtr sp = it->second.lock()) {
                return sp;
            }
        }
        return nullptr;
    }
    
private:
    // Use a weak reference to the object.
    using _IdToInstanceMap = std::unordered_map<std::string, TWeakPtr>;
    _IdToInstanceMap idInstanceMap;
};

/// Retreives the active render settings prim path from the input scene index
/// \p si. Returns true with the result in \p primPath if the path points to
/// a render settings prim with a valid prim container, and false otherwise.
HD_API
bool
HasActiveRenderSettingsPrim(
    const HdSceneIndexBaseRefPtr &si,
    SdfPath *primPath = nullptr);

/// Retreives the active render pass prim path from the input scene index
/// \p si. Returns true with the result in \p primPath if the path points to
/// a render pass prim with a valid prim container, and false otherwise.
HD_API
bool
HasActiveRenderPassPrim(
    const HdSceneIndexBaseRefPtr &si,
    SdfPath *primPath = nullptr);

/// Retreives the current frame number from the input scene index \p si. 
/// Returns true if a data source for the associated locator was found
/// with the result in \p frame, and false otherwise.
HD_API
bool
GetCurrentFrame(const HdSceneIndexBaseRefPtr &si, double *frame);

/// Translate the given aspect ratio conform policy \p token into an equivalent 
/// CameraUtilConformWindowPolicy enum. 
HD_API
CameraUtilConformWindowPolicy
ToConformWindowPolicy(const TfToken &token);

/// \ingroup group_hd_Diagnostics
///
/// Options controlling the behaviour of HdUtils::PrintSceneIndex.
struct PrintSceneIndexOptions
{
    /// When true, pointer addresses (0x... and @ ...) in the output are
    /// replaced with a fixed-width 'X' sequence so the result is stable
    /// across runs and suitable for baseline-comparison tests.
    bool sanitizeForDiff = false;

    /// When true, VtArray-valued sampled data sources with more than 10
    /// elements print "N values" instead of the full array contents.
    /// VtArray<SdfPath> is always printed in full regardless of size.
    bool suppressArrayValues = false;

    /// Maximum depth of container/vector recursion per prim. -1 (the default)
    /// means unlimited. See HdDebugPrintDataSourceOptions::maxDepth.
    int maxDepth = -1;
};

/// \ingroup group_hd_Diagnostics
///
/// Lexicographically sorts the scene index prims in the subtree rooted at
/// \p rootPath and writes them out.
HD_API
void
PrintSceneIndex(
    std::ostream &out,
    const HdSceneIndexBaseRefPtr &si,
    const SdfPath &rootPath = SdfPath::AbsoluteRootPath(),
    const PrintSceneIndexOptions &options = {});

/// Convert the supplied HdMaterialNetworkMap to an HdMaterialNetworkSchema 
/// container data source.
HD_API
HdContainerDataSourceHandle
ConvertHdMaterialNetworkToHdMaterialNetworkSchema(
    const HdMaterialNetworkMap& hdNetworkMap);

/// Convert the supplied HdMaterialNetworkMap to an HdMaterialSchema 
/// container data source.
HD_API
HdContainerDataSourceHandle
ConvertHdMaterialNetworkToHdMaterialSchema(
    const HdMaterialNetworkMap &hdNetworkMap);

/// Convert the supplied VtDictionary to a retained container data source.
HD_API
HdContainerDataSourceHandle
ConvertVtDictionaryToContainerDS(const VtDictionary &dict);

}

PXR_NAMESPACE_CLOSE_SCOPE

#endif // PXR_IMAGING_HD_UTILS_H
