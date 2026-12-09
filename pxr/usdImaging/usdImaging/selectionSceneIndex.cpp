//
// Copyright 2022 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#include "pxr/usdImaging/usdImaging/selectionSceneIndex.h"

#include "pxr/usd/usdHydra/tokens.h"

#include "pxr/usdImaging/usdImaging/debugCodes.h"
#include "pxr/usdImaging/usdImaging/tokens.h"
#include "pxr/usdImaging/usdImaging/usdPrimInfoSchema.h"

#include "pxr/imaging/hd/concatenatedVectorDataSource.h"
#include "pxr/imaging/hd/instanceIndicesSchema.h"
#include "pxr/imaging/hd/instanceSchema.h"
#include "pxr/imaging/hd/instancedBySchema.h"
#include "pxr/imaging/hd/instancerTopologySchema.h"
#include "pxr/imaging/hd/retainedDataSource.h"
#include "pxr/imaging/hd/sceneIndex.h"
#include "pxr/imaging/hd/sceneIndexPrimView.h"
#include "pxr/imaging/hd/selectionSchema.h"
#include "pxr/imaging/hd/selectionsSchema.h"
#include "pxr/imaging/hd/tokens.h"

#include "pxr/usd/sdf/path.h"

#include "pxr/base/tf/scopeDescription.h"
#include "pxr/base/trace/trace.h"
#include "pxr/base/vt/types.h"
#include "pxr/base/work/loops.h"

#include <cstddef>
#include <tuple>
#include <utility>
#include <vector>

PXR_NAMESPACE_OPEN_SCOPE

TF_DEFINE_ENV_SETTING(
    USDIMAGING_SELECTION_USES_INCLUDE_NAMESPACE_DESCENDANTS, false,
    "If true, the UsdImagingSelectionSceneIndex leaves traversing the "
    "scene index to select the namespace descendants of a selected prim "
    "path to clients, such as HdxSelectionSceneIndexObserver.");

namespace UsdImagingSelectionSceneIndex_Impl
{

// The following struct's align with the selection Hydra schemata.
//
// Data for HdInstanceIndicesSchema.
//
// Consider a piece of geometry within a prototype which is instanced.
// In particular, it has a data source for "instancedBy".
//
// Note that the instancer instancing the geometry can have multiple
// prototypes, given as array.
//
// To select particular instances of this geometry, we give the following
// information:
//
struct _InstanceIndices
{
    // The instancer.
    SdfPath instancer;
    // The index of the prototype within the prototypes of the above instancer.
    int prototypeIndex = 0;
    // The selected instances.
    VtIntArray instanceIndices;
};

// Data for HdInstanceIndicesVectorSchema
//
// Consider a piece of geometry within a prototype which is instanced
// by an instancer within a prototype which is instanced, ...
//
// To select a particular instance of this geometry, we need to store
// _InstanceIndices at each level.
// We do this starting with the outermost instancer.
//
using _InstanceIndicesVector = std::vector<_InstanceIndices>;

// Data for HdSelectionSchema
struct _Selection
{
    // In the future, this might contain further information such as which
    // highlighting mode is used or whether some subset of faces, ...
    // is selected.

    // Which nested instances of this piece of geometry are selected.
    _InstanceIndicesVector nestedInstanceIndices;
};

// Data for HdSelectionsSchema.
using _Selections = std::vector<_Selection>;

// Information shared between scene index and data sources.
struct _SelectionInfo
{
    // The selection state by path in the scene index.
    std::map<SdfPath, _Selections> primToSelections;
};

HdContainerDataSourceHandle
_ToDs(const _InstanceIndices &i)
{
    return
        HdInstanceIndicesSchema::Builder()
            .SetInstancer(
                HdRetainedTypedSampledDataSource<SdfPath>::New(
                    i.instancer))
            .SetPrototypeIndex(
                HdRetainedTypedSampledDataSource<int>::New(
                    i.prototypeIndex))
            .SetInstanceIndices(
                HdRetainedTypedSampledDataSource<VtIntArray>::New(
                    i.instanceIndices))
            .Build();
}

HdVectorDataSourceHandle
_ToDs(const _InstanceIndicesVector &v)
{
    if (v.empty()) {
        return nullptr;
    }

    std::vector<HdDataSourceBaseHandle> r;
    r.reserve(v.size());
    for (const auto &i : v) {
        r.push_back(_ToDs(i));
    }

    return HdRetainedSmallVectorDataSource::New(
        r.size(),
        r.data());
}

HdContainerDataSourceHandle
_ToDs(const _Selection &s)
{
    static HdBoolDataSourceHandle const nsDs =
        TfGetEnvSetting(USDIMAGING_SELECTION_USES_INCLUDE_NAMESPACE_DESCENDANTS)
            ? HdRetainedTypedSampledDataSource<bool>::New(true)
            : nullptr;

    return
        HdSelectionSchema::Builder()
            .SetStyle(
                HdSelectionSchema::BuildStyleDataSource(
                    HdSelectionSchemaTokens->select))
            .SetNestedInstanceIndices(
                _ToDs(s.nestedInstanceIndices))
            .SetIncludeNamespaceDescendants(nsDs)
            .Build();
}

HdVectorDataSourceHandle
_ToDs(const _Selections &s)
{
    if (s.empty()) {
        return nullptr;
    }

    std::vector<HdDataSourceBaseHandle> r;
    r.reserve(s.size());
    for (const auto &i : s) {
        r.push_back(_ToDs(i));
    }

    return HdRetainedSmallVectorDataSource::New(
        r.size(),
        r.data());
}

// Populate selections data source for prims using _SelectionInfo
//
class _PrimSource : public HdContainerDataSource
{
public:
    HD_DECLARE_DATASOURCE(_PrimSource);

    _PrimSource(HdContainerDataSourceHandle const &inputPrimSource,
                _SelectionInfoSharedPtr const &selectionInfo,
                const SdfPath &primPath)
        : _inputPrimSource(inputPrimSource)
        , _selectionInfo(selectionInfo)
        , _primPath(primPath)
    {
    }

    TfTokenVector GetNames() override
    {
        TfTokenVector names = _inputPrimSource->GetNames();
        auto it = _selectionInfo->primToSelections.find(_primPath);
        if (it != _selectionInfo->primToSelections.end()) {
            names.push_back(HdSelectionsSchema::GetSchemaToken());
        }
        return names;
    }

    HdDataSourceBaseHandle Get(const TfToken &name) override
    {
        HdDataSourceBaseHandle const inputSrc = _inputPrimSource->Get(name);
        if (name != HdSelectionsSchema::GetSchemaToken()) {
            return inputSrc;
        }

        auto it = _selectionInfo->primToSelections.find(_primPath);
        if (it == _selectionInfo->primToSelections.end()) {
            return inputSrc;
        }

        return
            HdConcatenatedVectorDataSource::ConcatenatedVectorDataSources(
                HdVectorDataSource::Cast(inputSrc),
                _ToDs(it->second));
    }

private:
    HdContainerDataSourceHandle const _inputPrimSource;
    _SelectionInfoSharedPtr const _selectionInfo;
    const SdfPath _primPath;
};

///////////////////////////////////////////////////////////////////////////////
//
// Code to convert USD paths to scene index paths and nested instance
// indices.

struct _PrimAndNestedInstanceIndices
{
    SdfPath prim;
    _InstanceIndicesVector nestedInstanceIndices;
};

// Safe accessor for vector data source.
SdfPath
_GetPath(HdPathArrayDataSourceHandle const dataSource,
         const int index)
{
    if (index < 0) {
        return SdfPath();
    }

    if (!dataSource) {
        return SdfPath();
    }

    const VtArray<SdfPath> paths = dataSource->GetTypedValue(0.0f);

    if (!(static_cast<size_t>(index) < paths.size())) {
        return SdfPath();
    }

    return paths[index];
}

// An instancer can have multiple prototypes stored in an array.
//
// Get the index of the given prototype in that array.
int
_GetIndexOfPrototype(const HdInstancerTopologySchema &schema,
                     const SdfPath &prototype)
{
    HdPathArrayDataSourceHandle const prototypesDs = schema.GetPrototypes();
    if (!prototypesDs) {
        return 0;
    }
    const VtArray<SdfPath> &prototypes = prototypesDs->GetTypedValue(0.0f);
    for (size_t i = 0; i < prototypes.size(); i++) {
        if (prototypes[i] == prototype) {
            return static_cast<int>(i);
        }
    }
    return 0;
}

// All instances for the prototype.
VtIntArray
_GetInstanceIndicesForPrototype(
    const HdInstancerTopologySchema &instancerTopologySchema,
    const int prototypeIndex)
{
    const HdIntArrayDataSourceHandle ds =
        instancerTopologySchema.GetInstanceIndices().GetElement(prototypeIndex);
    if (!ds) {
        return {};
    }
    return ds->GetTypedValue(0.0f);
}

// If the prim in the scene index at prototypePath is a prototype,
// return _InstanceIndices to select all instances of the prototype.
// If the prim is not a prototype, _InstanceIndices::instancer will
// be empty.
//
// A prim is considered a prototype if its instancedBy data source
// identifies an instancer (that is a prim with an instancer topology
// data source) and the instancer's prototype paths includes the prim
// itself.
//
_InstanceIndices
_ComputeAllInstanceIndicesForPrototype(
    HdSceneIndexBaseRefPtr const &sceneIndex,
    const SdfPath &prototypePath)
{
    TRACE_FUNCTION();

    HdContainerDataSourceHandle const primSource =
        sceneIndex->GetPrim(prototypePath).dataSource;
    const HdInstancedBySchema instancedBySchema =
        HdInstancedBySchema::GetFromParent(primSource);
    HdPathArrayDataSourceHandle const instancersDs =
        instancedBySchema.GetPaths();
    if (!instancersDs) {
        return { };
    }

    const VtArray<SdfPath> &instancers = instancersDs->GetTypedValue(0.0f);
    if (instancers.empty()) {
        return { };
    }

    if (instancers.size() > 1) {
        TF_CODING_ERROR("Expected at most one instancer");
    }

    const SdfPath &instancer = instancers[0];
    const HdInstancerTopologySchema instancerTopologySchema =
        HdInstancerTopologySchema::GetFromParent(
            sceneIndex->GetPrim(instancer).dataSource);
    const int prototypeIndex =
        _GetIndexOfPrototype(instancerTopologySchema, prototypePath);

    return {
        instancer,
        prototypeIndex,
        _GetInstanceIndicesForPrototype(
            instancerTopologySchema, prototypeIndex)
    };
}

// If a prim in the scene index at prototypePath is a prototype (see above),
// returns the nested instance indices to select all instances of the
// prototype.
//
// That is, if the instancer instancing the prototype is itself in a
// prototype that is instances, and so on... include the instance indices
// for each level of nesting.
//
_InstanceIndicesVector
_ComputeAllNestedInstanceIndicesForPrototype(
    HdSceneIndexBaseRefPtr const &sceneIndex,
    const SdfPath &prototypePath)
{
    TRACE_FUNCTION();

    std::vector<_InstanceIndices> result;

    SdfPath path = prototypePath;

    while (true) {
        _InstanceIndices instanceIndices =
            _ComputeAllInstanceIndicesForPrototype(
                sceneIndex, path);

        if (TfDebug::IsEnabled(USDIMAGING_SELECTION)) {
            if (!instanceIndices.instancer.IsEmpty()) {
                TF_DEBUG(USDIMAGING_SELECTION).Msg(
                    "                Protoype %s is instanced by instancer %s "
                    "(as its %d. prototype)\n"
                    "                    Instance indices: %s\n",
                    path.GetText(),
                    instanceIndices.instancer.GetText(),
                    instanceIndices.prototypeIndex,
                    TfStringify(instanceIndices.instanceIndices).c_str());
            }
        }

        path = instanceIndices.instancer;

        if (path.IsEmpty()) {
            std::reverse(result.begin(), result.end());
            return result;
        }
        result.push_back(std::move(instanceIndices));
    }
    // Make compiler happy.
    return {};
}

std::vector<_PrimAndNestedInstanceIndices>
_ComputePiPropagatedPathsAndNestedInstanceIndices(
    HdSceneIndexBaseRefPtr const &sceneIndex,
    HdContainerDataSourceHandle const &primSource)
{
    TRACE_FUNCTION();

    std::vector<_PrimAndNestedInstanceIndices> result;

    UsdImagingUsdPrimInfoSchema schema =
        UsdImagingUsdPrimInfoSchema::GetFromParent(primSource);
    HdContainerDataSourceHandle propagatedPrototypesDs =
        schema.GetPiPropagatedPrototypes();
    if (!propagatedPrototypesDs) {
        return result;
    }

    for (const TfToken &name : propagatedPrototypesDs->GetNames()) {
        const HdPathArrayDataSourceHandle propagatedPrototypeDs =
            HdPathArrayDataSource::Cast(propagatedPrototypesDs->Get(name));
        if (!propagatedPrototypeDs) {
            continue;
        }

        const VtArray<SdfPath> &propagatedPrototypes =
            propagatedPrototypeDs->GetTypedValue(0.0f);

        for (const SdfPath &propagatedPrototype : propagatedPrototypes) {
            TF_DEBUG(USDIMAGING_SELECTION).Msg(
                "            Prim is PI prototype with propagated copy at %s\n",
                propagatedPrototype.GetText());

            result.push_back({ propagatedPrototype,
                _ComputeAllNestedInstanceIndicesForPrototype(
                    sceneIndex, propagatedPrototype)});
        }
    }
    return result;
}

// Compute prototype path and a container data source conforming to
// HdInstanceIndicesSchema given the instance schema of an instance prim
// and the instancer topology schema of the corresponding instancer
// prim.
std::pair<SdfPath, _InstanceIndices>
_ComputeNiPrototypePathAndInstanceIndices(
    HdInstanceSchema &instance,
    HdInstancerTopologySchema &instancerTopology)
{
    TRACE_FUNCTION();

    SdfPath prototypePath;

    // Set instancer path.
    _InstanceIndices result;
    if (HdPathDataSourceHandle const instancerDs = instance.GetInstancer()) {
        result.instancer = instancerDs->GetTypedValue(0.0f);
    }

    if (HdIntDataSourceHandle const prototypeIndexDs =
                    instance.GetPrototypeIndex()) {

        // Set prototype id, the index into the prototypes of the instancer.
        result.prototypeIndex = prototypeIndexDs->GetTypedValue(0.0f);

        // Use the index to get the prototype path from the instancer.
        prototypePath = _GetPath(
            instancerTopology.GetPrototypes(),
            result.prototypeIndex);
    }

    if (HdIntDataSourceHandle const instanceIndexDs =
                    instance.GetInstanceIndex()) {
        // Note that an instance has a unique instance index, but
        // HdInstanceIndicesSchema can have a list of indices.
        // So we need to wrap it.
        result.instanceIndices = { instanceIndexDs->GetTypedValue(0.0f) };
    }

    return { prototypePath, result };
}

// Check whether the prim at the given path is an instance.
// If yes, return the prototype path and a container data source
// conforming to HdInstanceIndicesSchema.
std::pair<SdfPath, _InstanceIndices>
_ComputeNiPrototypePathAndInstanceIndices(
    HdSceneIndexBaseRefPtr const &sceneIndex,
    HdContainerDataSourceHandle const &primSource)
{
    TRACE_FUNCTION();

    // Extract instance information.
    HdInstanceSchema instanceSchema =
      HdInstanceSchema::GetFromParent(primSource);

    HdPathDataSourceHandle const instancerPathDs = instanceSchema.GetInstancer();
    if (!instancerPathDs) {
        return { SdfPath(), { SdfPath(), 0, {}} };
    }

    // Extract information of instancer realizing this instance.
    const SdfPath instancerPath = instancerPathDs->GetTypedValue(0.0f);
    HdInstancerTopologySchema instancerTopologySchema =
        HdInstancerTopologySchema::GetFromParent(
            sceneIndex->GetPrim(instancerPath).dataSource);

    return _ComputeNiPrototypePathAndInstanceIndices(
        instanceSchema, instancerTopologySchema);
}

_PrimAndNestedInstanceIndices
_TranslatePathToNiPrototype(
    HdSceneIndexBaseRefPtr const &sceneIndex,
    HdContainerDataSourceHandle const &primSource,
    const _PrimAndNestedInstanceIndices &primAndInstanceIndices)
{
    TRACE_FUNCTION();

    SdfPath prototypePath;
    _InstanceIndices instanceIndices;
    std::tie(prototypePath, instanceIndices) =
        _ComputeNiPrototypePathAndInstanceIndices(
            sceneIndex,
            primSource);

    if (prototypePath.IsEmpty()) {
        return primAndInstanceIndices;
    }

    TF_DEBUG(USDIMAGING_SELECTION).Msg(
        "            Prim is USD native instance of prototype %s\n",
        prototypePath.GetText());

    // If we hit an instance, we need to replace the path to
    // the prototype (in the scene index) that this instance
    // is instancing. More precisely, the prototype that
    // was added by the prototype propagating scene index after
    // instancing aggregation.

    _PrimAndNestedInstanceIndices result{
        prototypePath, primAndInstanceIndices.nestedInstanceIndices};
    
    if (!instanceIndices.instancer.IsEmpty()) {
        TF_DEBUG(USDIMAGING_SELECTION).Msg(
            "                Instancer: %s\n"
            "                Instance indices: %s\n",
            instanceIndices.instancer.GetText(),
            TfStringify(instanceIndices.instanceIndices).c_str());

        // If we hit an instance, record the instancing info such
        // as what instancer was added by instance aggregation to
        // realize this instance and what the instance index within
        // that instancer is.
        result.nestedInstanceIndices.push_back(
            std::move(instanceIndices));
    }

    TF_DEBUG(USDIMAGING_SELECTION).Msg(
        "            New path: %s\n",
        result.prim.GetText());

    return result;
}

_InstanceIndicesVector
_Concat(const _InstanceIndicesVector &a,
        const _InstanceIndicesVector &b)
{
    _InstanceIndicesVector result = a;
    result.insert(result.end(), b.begin(), b.end());
    return result;
}

// If we hit a prototype instanced by a point instancer, the propagating
// scene index will have made a copy of the prototype. We need to select
// this copy as well. Add the copy to the entries.
void
_AddPiPropagatedPrototypes(
    HdSceneIndexBaseRefPtr const &sceneIndex,
    HdContainerDataSourceHandle const &primSource,
    const _PrimAndNestedInstanceIndices &primAndInstanceIndices,
    std::vector<_PrimAndNestedInstanceIndices> * const newPrimAndInstanceIndices)
{
    TRACE_FUNCTION();

    const std::vector<_PrimAndNestedInstanceIndices> propagatedPathsAndIndices =
        _ComputePiPropagatedPathsAndNestedInstanceIndices(
            sceneIndex, primSource);

    for (const auto &propagatedPathAndIndices : propagatedPathsAndIndices) {

        TF_DEBUG(USDIMAGING_SELECTION).Msg(
            "            New path: %s\n",
            propagatedPathAndIndices.prim.GetText());

        newPrimAndInstanceIndices->push_back(
            { propagatedPathAndIndices.prim,
              _Concat(primAndInstanceIndices.nestedInstanceIndices,
                      propagatedPathAndIndices.nestedInstanceIndices)});
    }
}

// Given the instancing information to select a prim at
// primAndInstanceIndices.prim, compute the information to select
// it in the scene index, translating it to the prototype if the prim
// is a native instance or adding the propagated prototypes if the prim
// is a point instancer prototype.
void
_ComputeSceneIndexPrimsAndInstanceIndicesHelper(
    HdSceneIndexBaseRefPtr const &sceneIndex,
    const _PrimAndNestedInstanceIndices &primAndInstanceIndices,
    std::vector<_PrimAndNestedInstanceIndices> * const result)
{
    TRACE_FUNCTION();

    const SdfPath &prim = primAndInstanceIndices.prim;

    TF_DEBUG(USDIMAGING_SELECTION).Msg(
        "            Scene index prim to process: %s\n",
        prim.GetText());


    HdContainerDataSourceHandle const primSource =
        sceneIndex->GetPrim(prim).dataSource;

    result->push_back(
        _TranslatePathToNiPrototype(
            sceneIndex,
            primSource,
            primAndInstanceIndices));

    _AddPiPropagatedPrototypes(
        sceneIndex,
        primSource,
        primAndInstanceIndices,
        result);
}

// Given a usd proxy path, computes the corresponding paths in the scene index
// and the necessary instancing information.
//
// Example 1:
//
// def PointInstancer "MyInstancer"
// {
//     point3f[] positions = [(3, 0, 0), (-3, 0, 0)]
//     int[] protoIndices = [0, 0]
//     rel prototypes = [
//         </MyPrototype>
//     ]
// }
//
// def Xform "MyPrototype" {
//     def Cube "Cube"
//     {
//     }
// }
//
// The NI and PI prototype propagating scene indices turn this into:
//
// /MyInstancer
//     primType: instancer
//     dataSource:
//         instancerTopology:
//             prototypes: [ /MyPrototypes/ForInstancer52...82 ]
//             ...
//         ...
// /MyPrototype
//     primType: ""
//     dataSource:
//         __usdPrimInfo:
//             piPropagatedPrototypes:
//                 ForInstacner52...82: /MyPrototype/ForInstancer52...82
//             ...
//         ...
// /MyPrototype/Cube
//     primType: cube
// /MyPrototype/ForInstancer52...82
//     primType: ""
//     dataSource:
//         instancedBy:
//             paths: [/MyInstancer]
//             prototypeRoots: [/MyPrototype/ForInstancer52...82]
//         ...
// /MyPrototype/ForInstancer52...82/Cube
//     primType: cube
//     dataSource:
//         instancedBy:
//             paths: [/MyInstancer]
//             prototypeRoots: [/MyPrototype/ForInstancer52...82]
//         ...
//
// Assume that the UsdPrim /MyPrototype/Cube was selected.
//
// We start with /MyPrototype. Note that it has piPropagatedPrototypes
// information. Thus, at this point,
// std::vector<_PrimAndNestedInstanceIndice> contains the following selection
// information:
// prim: /MyPrototype:
//     nestedInstanceIndices: []
// prim: /MyPrototype/ForInstancer52...82:
//     nestedInstanceIndices: [
//         instancer: /MyInstancer
//         prototypeIndex: 0
//         instanceIndices: [ 0, 1 ]
//       ]
//
// We then process Cube from /MyPrototype/Cube and append it to the above
// selection information. Note that neither /MyPrototype/Cube nor
// /MyPrototype/ForInstancer52...82/Cube has any piPropagatedPrototypes
// information, so this just becomes:
//
// prim: /MyPrototype/Cube:
//     nestedInstanceIndices: []
// prim: /MyPrototype/ForInstancer52...82/Cube:
//     nestedInstanceIndices: [
//         instancer: /MyInstancer
//         prototypeIndex: 0
//         instance indices: [ 0, 1 ]
//       ]
//
//
// Example 2:
//
// def Xform "MyPrototype"
// {
//    def Cube "cube"
//    {
//    }
// }
//
// def Xform "Instance1"
// (
//    instanceable = true
//    references = </MyPrototype>
// )
// {
//    double3 xformOp:translate = (0, 4, 0)
//    uniform token[] xformOpOrder = ["xformOp:translate"]
// }
//
// The NI and PI prototype propagating scene indices turn this into:
//
// /Instance1
//     primType: ""
//     dataSource:
//         instance:
//             instancer: /UsdNiPropagatedPrototypes/NoPrimvars_NoMaterialBindings/__Prototype_1/UsdNiInstancer
//             prototypeIndex: 0
//             instanceIndex: 0
//         ...
// /UsdNiPropagatedPrototypes
// /UsdNiPropagatedPrototypes/NoPrimvars_NoMaterialBindings
// /UsdNiPropagatedPrototypes/NoPrimvars_NoMaterialBindings/__Prototype_1
//     primType: ""
// /UsdNiPropagatedPrototypes/NoPrimvars_NoMaterialBindings/__Prototype_1/UsdNiInstancer
//     primType: instancer
//     dataSource:
//         instancerTopology:
//             instanceLocations: [ /Instance1 ]
//             prototypes: [ /UsdNiPropagatedPrototypes/NoPrimvars_NoMaterialBindings/__Prototype_1/UsdNiInstancer/UsdNiPrototype ]
//             ...
//         ...
// /UsdNiPropagatedPrototypes/NoPrimvars_NoMaterialBindings/__Prototype_1/UsdNiInstancer/UsdNiPrototype
//     primType: ""
// /UsdNiPropagatedPrototypes/NoPrimvars_NoMaterialBindings/__Prototype_1/UsdNiInstancer/UsdNiPrototype/cube
//     primType: cube
//
// Assume we select /Instance1/Cube in USD.
//
// We start with /Instance1. The prim at that path has an instance data source.
// Thus, /Instance1 is translated into the following
// std::vector<_PrimAndNestedInstanceIndice>:
//
// prim: /UsdNiPropagatedPrototypes/NoPrimvars_NoMaterialBindings/__Prototype_1/UsdNiInstancer/UsdNiPrototype
//     nestedInstanceIndices: [
//         instancer: /UsdNiPropagatedPrototypes/NoPrimvars_NoMaterialBindings/__Prototype_1/UsdNiInstancer
//         prototypeIndex: 0
//         instanceIndices: [ 0 ]
//
// Next, we process Cube from /Instance1/Cube. Since
// /UsdNiPropagatedPrototypes/NoPrimvars_NoMaterialBindings/__Prototype_1/UsdNiInstancer/UsdNiPrototype/cube
// has no pi propagated or instance data source, we simply append "Cube":
//
// prim: /UsdNiPropagatedPrototypes/NoPrimvars_NoMaterialBindings/__Prototype_1/UsdNiInstancer/UsdNiPrototype/Cube
//     nestedInstanceIndices: [
//         instancer: /UsdNiPropagatedPrototypes/NoPrimvars_NoMaterialBindings/__Prototype_1/UsdNiInstancer
//         prototypeIndex: 0
//         instanceIndices: [ 0 ]
//
std::vector<_PrimAndNestedInstanceIndices>
_ComputeSceneIndexPrimsAndInstanceIndices(
    HdSceneIndexBaseRefPtr const &sceneIndex,
    const SdfPath &usdPath)
{
    TRACE_FUNCTION();

    static const _PrimAndNestedInstanceIndices root{
        SdfPath::AbsoluteRootPath(), {}};

    std::vector<_PrimAndNestedInstanceIndices> result = { root };

    // Iterate through elements of path and build up path in scene index,
    // replacing the path if we hit a native instance.
    for (const SdfPath &usdPrefix : usdPath.GetPrefixes()) {
        const TfToken primName = usdPrefix.GetNameToken();

        TF_DEBUG(USDIMAGING_SELECTION).Msg(
            "    Processing next path element of usdPath: %s\n",
            primName.GetText());

        std::vector<_PrimAndNestedInstanceIndices> newResult;

        for (_PrimAndNestedInstanceIndices &primAndIndices : result) {
            primAndIndices.prim = primAndIndices.prim.AppendChild(primName);
            _ComputeSceneIndexPrimsAndInstanceIndicesHelper(
                sceneIndex, std::move(primAndIndices), &newResult);
        }

        result = std::move(newResult);
    }

    if (ARCH_UNLIKELY(TfDebug::IsEnabled(USDIMAGING_SELECTION))) {
        TF_DEBUG(USDIMAGING_SELECTION).Msg(
            "    usdPath expanded to scene index paths:\n");
        for (const auto &primAndNestedInstanceIndices : result) {
            TF_DEBUG(USDIMAGING_SELECTION).Msg(
                "         %s\n",
                primAndNestedInstanceIndices.prim.GetText());
            for (const auto &instanceIndices :
                     primAndNestedInstanceIndices.nestedInstanceIndices) {
                TF_DEBUG(USDIMAGING_SELECTION).Msg(
                    "            instancer: %s\n",
                    instanceIndices.instancer.GetText());
                TF_DEBUG(USDIMAGING_SELECTION).Msg(
                    "            prototypeIndex: %d\n",
                    instanceIndices.prototypeIndex);
                TF_DEBUG(USDIMAGING_SELECTION).Msg(
                    "            instanceIndices:");
                for (const int i : instanceIndices.instanceIndices) {
                    TF_DEBUG(USDIMAGING_SELECTION).Msg(" %d", i);
                }
                TF_DEBUG(USDIMAGING_SELECTION).Msg("\n");
            }
        }
    }

    return result;
}

bool
_IsGenerativeProcedural(const HdSceneIndexPrim& prim)
{
    // Technically, generative procedurals do not need to have this type.
    // The generativeProceduralResolvingSceneIndex can be configured to
    // look for specific types.
    return prim.primType == UsdHydraTokens->hydraGenerativeProcedural;
}

struct _Node
{
    SdfPath prim;
    bool skipped = false;
    SdfPath niPrototype;
    SdfPath niInstancer;
    int niPrototypeIndex = 0;
    VtIntArray niInstanceIndices;
    bool supportsSelection = false;
    std::vector<_PrimAndNestedInstanceIndices> piPropagatedSeeds;
    SdfPathVector childPrims;
    size_t childBegin = 0;
    size_t childEnd = 0;
};

void
_ClassifyNodes(
    const size_t begin,
    const size_t end,
    const _PrimAndNestedInstanceIndices& seed,
    const HdSceneIndexBaseRefPtr& sceneIndex,
    std::vector<_Node>* const nodes)
{
    for (size_t i = begin; i < end; ++i) {
        _Node& node = (*nodes)[i];

        if (node.prim.GetNameToken() ==
            UsdImagingTokens->niPropagatedPrototypesScope) {
            //
            // Do not descend into the NI propagated prototypes here.
            //
            // That is: the fact that the user selects a namespace ancestor
            // of a NI propagated prototype is accidental. The relevant
            // information for populating the selection schema of the
            // geometry in a NI propagated prototype is which corresponding
            // instances are selected. See HYD-3646.
            //
            node.skipped = true;
            continue;
        }

        const HdSceneIndexPrim prim = sceneIndex->GetPrim(node.prim);

        SdfPath prototypePath;
        _InstanceIndices instanceIndices;
        std::tie(prototypePath, instanceIndices) =
            _ComputeNiPrototypePathAndInstanceIndices(
                sceneIndex,
                prim.dataSource);
        const bool isNativeInstance = !prototypePath.IsEmpty();

        if (isNativeInstance) {
            node.niPrototype = std::move(prototypePath);
            node.niInstancer = std::move(instanceIndices.instancer);
            node.niPrototypeIndex = instanceIndices.prototypeIndex;
            node.niInstanceIndices = std::move(instanceIndices.instanceIndices);
        } else {
            _PrimAndNestedInstanceIndices primAndNestedInstanceIndices = seed;
            primAndNestedInstanceIndices.prim = node.prim;

            // Check if this prim is the prototype of a point instancer.
            // If yes, note the corresponding propagated prototype to add to
            // the seeds below.
            _AddPiPropagatedPrototypes(
                sceneIndex,
                prim.dataSource,
                primAndNestedInstanceIndices,
                &node.piPropagatedSeeds);

            node.supportsSelection = HdPrimTypeIsGprim(prim.primType) ||
                _IsGenerativeProcedural(prim);
        }

        node.childPrims = sceneIndex->GetChildPrimPaths(node.prim);
    }
}

static const size_t _grainSize = 32;

std::vector<_Node>
_TraverseDescendants(
    const _PrimAndNestedInstanceIndices& seed,
    const HdSceneIndexBaseRefPtr& sceneIndex)
{
    TRACE_FUNCTION();

    std::vector<_Node> nodes(1);
    nodes[0].prim = seed.prim;

    size_t levelBegin = 0;
    size_t levelEnd = nodes.size();

    while (levelBegin < levelEnd) {
        if (levelEnd - levelBegin < _grainSize) {
            // Too few prims to be worth spawning tasks for.
            _ClassifyNodes(levelBegin, levelEnd, seed, sceneIndex, &nodes);
        } else {
            WorkParallelForN(
                levelEnd - levelBegin,
                [&](const size_t begin, const size_t end) {
                    _ClassifyNodes(
                        levelBegin + begin, levelBegin + end,
                        seed, sceneIndex, &nodes);
                },
                _grainSize);
        }

        for (size_t i = levelBegin; i < levelEnd; ++i) {
            const SdfPathVector childPrims = std::move(nodes[i].childPrims);
            nodes[i].childPrims = SdfPathVector();

            const size_t childBegin = nodes.size();
            for (const SdfPath& childPrim : childPrims) {
                nodes.emplace_back();
                nodes.back().prim = childPrim;
            }
            nodes[i].childBegin = childBegin;
            nodes[i].childEnd = nodes.size();
        }

        levelBegin = levelEnd;
        levelEnd = nodes.size();
    }

    return nodes;
}

// For each seed, traverses the name space children and collects them
// recursively as follows:
// - If it is just a normal prim, add it to the result.
// - It it is a normal prim but also the prototype of a point instancer,
//   add the corresponding propagated prototype to the result.
// - If it is a native instance, aggregate them by prototype and instancer
//   and add the prototype to the result with the respective instance indices.
//
// Traversal is wavefront (serial in depth, parallel in breadth). This allows
// us to parallelize while still skipping descending into propagated native
// prototypes.
std::vector<_PrimAndNestedInstanceIndices>
_ExpandToDescendants(
    std::vector<_PrimAndNestedInstanceIndices> &&seeds,
    HdSceneIndexBaseRefPtr const &sceneIndex)
{
    TRACE_FUNCTION();

    std::vector<_PrimAndNestedInstanceIndices> result;

    // Breadth first recursion as described above.
    size_t i = 0;
    while(i < seeds.size()) {
        using NiInstanceSignature =
            std::tuple<
                SdfPath, // Propagated native prototype
                SdfPath, // Instancer
                int>; // Prototype index

        std::map<NiInstanceSignature, VtIntArray>
            niInstanceSignatureToInstanceIndices;

        TF_DEBUG(USDIMAGING_SELECTION).Msg(
            "        Processing seed %s\n",
            seeds[i].prim.GetText());

        const _PrimAndNestedInstanceIndices seed = seeds[i];
        std::vector<_Node> nodes = _TraverseDescendants(seed, sceneIndex);
        std::vector<size_t> stack;
        stack.push_back(0);

        while (!stack.empty()) {
            _Node& node = nodes[stack.back()];
            stack.pop_back();

            for (size_t ci = node.childEnd; ci > node.childBegin; --ci) {
                stack.push_back(ci - 1);
            }

            if (node.skipped) {
                continue;
            }

            if (!node.niPrototype.IsEmpty()) {
                // Aggregate native instances.
                const NiInstanceSignature sig{
                    std::move(node.niPrototype),
                    std::move(node.niInstancer),
                    node.niPrototypeIndex};

                VtIntArray &indices =
                    niInstanceSignatureToInstanceIndices[sig];
                for (const int index : node.niInstanceIndices) {
                    indices.push_back(index);
                }
                continue;
            }

            for (_PrimAndNestedInstanceIndices& piPropagatedSeed :
                node.piPropagatedSeeds) {
                seeds.push_back(std::move(piPropagatedSeed));
            }

            if (node.supportsSelection) {
                _PrimAndNestedInstanceIndices
                    primAndNestedInstanceIndices = seed;
                primAndNestedInstanceIndices.prim = std::move(node.prim);
                result.push_back(std::move(primAndNestedInstanceIndices));
            }
        }

        // Process aggregated native instances.
        for (const auto &it : niInstanceSignatureToInstanceIndices) {
            _PrimAndNestedInstanceIndices primAndNestedInstanceIndices = seed;
            const SdfPath &niPropagatedPrototype = std::get<0>(it.first);
            const SdfPath &instancer = std::get<1>(it.first);
            const int &prototypeIndex = std::get<2>(it.first);

            primAndNestedInstanceIndices.prim = niPropagatedPrototype;
            primAndNestedInstanceIndices.nestedInstanceIndices.push_back(
                { instancer,
                  prototypeIndex,
                  /* instanceIndices = */ std::move(it.second) });

            seeds.push_back(primAndNestedInstanceIndices);
        }

        ++i;
    }

    return result;
}

}

using namespace UsdImagingSelectionSceneIndex_Impl;

UsdImagingSelectionSceneIndexRefPtr
UsdImagingSelectionSceneIndex::New(
    HdSceneIndexBaseRefPtr const &inputSceneIndex)
{
    return TfCreateRefPtr(
        new UsdImagingSelectionSceneIndex(
            inputSceneIndex));
}

UsdImagingSelectionSceneIndex::
UsdImagingSelectionSceneIndex(
        HdSceneIndexBaseRefPtr const &inputSceneIndex)
  : HdSingleInputFilteringSceneIndexBase(inputSceneIndex)
  , _selectionInfo(std::make_shared<_SelectionInfo>())
{
}

UsdImagingSelectionSceneIndex::~UsdImagingSelectionSceneIndex() = default;

HdSceneIndexPrim
UsdImagingSelectionSceneIndex::GetPrim(
    const SdfPath &primPath) const
{
    HdSceneIndexPrim result = _GetInputSceneIndex()->GetPrim(primPath);
    if (!result.dataSource) {
        return result;
    }

    result.dataSource = _PrimSource::New(
        result.dataSource, _selectionInfo, primPath);

    return result;
}

SdfPathVector
UsdImagingSelectionSceneIndex::GetChildPrimPaths(
    const SdfPath &primPath) const
{
    return _GetInputSceneIndex()->GetChildPrimPaths(primPath);
}

void
UsdImagingSelectionSceneIndex::AddSelection(
    const SdfPath &usdPath)
{
    TRACE_FUNCTION();

    TF_DESCRIBE_SCOPE("Selecting prims under %s", usdPath.GetText());

    TF_DEBUG(USDIMAGING_SELECTION).Msg(
        "UsdImagingSelectionSceneIndex::AddSelection(usdPath = %s)\n",
        usdPath.GetText());

    // From the USD path, compute the corresponding selections for
    // the paths in the scene index - taking into account, e.g.,
    // that selecting a native instance in USD should translate into
    // selecting the prototype and add to the selections schema the
    // index of the native instance.
    std::vector<_PrimAndNestedInstanceIndices> primsAndIndices =
        _ComputeSceneIndexPrimsAndInstanceIndices(
            _GetInputSceneIndex(),
            usdPath);

    // Unless clients expand the selection to namespace descendants
    // (through HdSelectionSchema::GetIncludeNamespaceDescendants),
    // we need to do it here.
    if (!TfGetEnvSetting(
            USDIMAGING_SELECTION_USES_INCLUDE_NAMESPACE_DESCENDANTS)) {
        primsAndIndices =
            _ExpandToDescendants(
                std::move(primsAndIndices),
                _GetInputSceneIndex());
    }

    SdfPathSet dirtiedPrims;

    for (const _PrimAndNestedInstanceIndices &primAndIndices : primsAndIndices) {
        const SdfPath &prim = primAndIndices.prim;
        _Selections &selections = _selectionInfo->primToSelections[prim];
        selections.push_back({ primAndIndices.nestedInstanceIndices });
        dirtiedPrims.insert(prim);
    }

    if (dirtiedPrims.empty()) {
        return;
    }

    HdSceneIndexObserver::DirtiedPrimEntries entries;
    entries.reserve(dirtiedPrims.size());
    for (const SdfPath &dirtiedPrim : dirtiedPrims) {
        static const HdDataSourceLocatorSet locators{
            HdSelectionsSchema::GetDefaultLocator()};
        entries.push_back({dirtiedPrim, locators});
    }

    {
        TRACE_FUNCTION_SCOPE("_SendPrimsDirtied");

        _SendPrimsDirtied(entries);
    }
}

void
UsdImagingSelectionSceneIndex::ClearSelection()
{
    TRACE_FUNCTION();

    TF_DEBUG(USDIMAGING_SELECTION).Msg(
        "UsdImagingSelectionSceneIndex::ClearSelection()\n");

    if (_selectionInfo->primToSelections.empty()) {
        return;
    }

    HdSceneIndexObserver::DirtiedPrimEntries entries;
    if (_IsObserved()) {
        TRACE_FUNCTION_SCOPE("_Create prims dirtied entries");

        entries.reserve(_selectionInfo->primToSelections.size());
        for (const auto &primAndSelections : _selectionInfo->primToSelections) {
            static const HdDataSourceLocatorSet locators{
                HdSelectionsSchema::GetDefaultLocator()};
            entries.emplace_back(primAndSelections.first, locators);
        }
    }

    _selectionInfo->primToSelections.clear();

    if (!entries.empty()) {
        TRACE_FUNCTION_SCOPE("_SendPrimsDirtied");

        _SendPrimsDirtied(entries);
    }
}

void
UsdImagingSelectionSceneIndex::_PrimsAdded(
    const HdSceneIndexBase &sender,
    const HdSceneIndexObserver::AddedPrimEntries &entries)
{
    _SendPrimsAdded(entries);
}

void
UsdImagingSelectionSceneIndex::_PrimsDirtied(
    const HdSceneIndexBase &sender,
    const HdSceneIndexObserver::DirtiedPrimEntries &entries)
{
    _SendPrimsDirtied(entries);
}

static
void
_DeletePrefix(const SdfPath &prefix,
              std::map<SdfPath, _Selections> * const m)
{
    auto it = m->lower_bound(prefix);
    while (it != m->end() && it->first.HasPrefix(prefix)) {
        it = m->erase(it);
    }
}

void
UsdImagingSelectionSceneIndex::_PrimsRemoved(
    const HdSceneIndexBase &sender,
    const HdSceneIndexObserver::RemovedPrimEntries &entries)
{
    TRACE_FUNCTION();

    if (!_selectionInfo->primToSelections.empty()) {
        TRACE_SCOPE("Deleting prefixes");
        for (const HdSceneIndexObserver::RemovedPrimEntry &entry : entries) {
            _DeletePrefix(
                entry.primPath,
                std::addressof(_selectionInfo->primToSelections));
        }
    }

    _SendPrimsRemoved(entries);
}

PXR_NAMESPACE_CLOSE_SCOPE
